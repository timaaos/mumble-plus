// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ProfileArchive.h"
#include "../ServerAvatar.h"

#include "Avatar.h"
#include "Cert.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <memory>
#include <openssl/pkcs12.h>

namespace {
// UUID-based OID for this fork's optional certificate-bag attribute (RFC 7292).
constexpr char profileOid[] = "2.25.172666976074750717491495583288581123294";
using Container             = std::unique_ptr< PKCS12, decltype(&PKCS12_free) >;
using Cert                  = std::unique_ptr< X509, decltype(&X509_free) >;
void freeSafes(STACK_OF(PKCS7) * safes) {
	sk_PKCS7_pop_free(safes, PKCS7_free);
}
void freeBags(STACK_OF(PKCS12_SAFEBAG) * bags) {
	sk_PKCS12_SAFEBAG_pop_free(bags, PKCS12_SAFEBAG_free);
}
using Safes = std::unique_ptr< STACK_OF(PKCS7), decltype(&freeSafes) >;
using Bags  = std::unique_ptr< STACK_OF(PKCS12_SAFEBAG), decltype(&freeBags) >;

Container parse(const QByteArray &data) {
	const auto *cursor = reinterpret_cast< const unsigned char * >(data.constData());
	Container container(d2i_PKCS12(nullptr, &cursor, static_cast< long >(data.size())), PKCS12_free);
	if (cursor != reinterpret_cast< const unsigned char * >(data.constData() + data.size()))
		container.reset();
	return container;
}

bool matches(PKCS12_SAFEBAG *bag, const QByteArray &der) {
	if (PKCS12_bag_type(bag) != NID_certBag)
		return false;
	Cert cert(PKCS12_SAFEBAG_get1_cert(bag), X509_free);
	if (!cert || i2d_X509(cert.get(), nullptr) != der.size())
		return false;
	QByteArray encoded(der.size(), Qt::Uninitialized);
	auto *p = reinterpret_cast< unsigned char * >(encoded.data());
	return i2d_X509(cert.get(), &p) == der.size() && encoded == der;
}

bool validAvatar(const QByteArray &data) {
	if (data.isEmpty())
		return true;
	if (data.size() > Avatar::MaxBytes || Avatar::format(data).isEmpty())
		return false;
	QBuffer input;
	input.setData(data);
	if (!input.open(QIODevice::ReadOnly))
		return false;
	QImageReader reader(&input, Avatar::format(data));
	reader.setAutoDetectImageFormat(false);
	const QSize side(Avatar::Side, Avatar::Side);
	if (reader.size() != side)
		return false;
	const int count = reader.imageCount();
	if (count < 1 || count > Avatar::MaxFrames)
		return false;
	for (int i = 0; i < count; ++i)
		if (reader.read().size() != side)
			return false;
	return true;
}

bool readFields(const ASN1_OCTET_STRING *value, LocalProfile &p) {
	const int size = ASN1_STRING_length(value);
	if (size <= 0 || size > 512 * 1024)
		return false;
	const QByteArray json(reinterpret_cast< const char * >(ASN1_STRING_get0_data(value)), size);
	const auto fields = QJsonDocument::fromJson(json).object();
	if (fields.value("version").toInt() != 1 || !fields.value("name").isString() || !fields.value("bio").isString()
		|| !fields.value("avatar").isString())
		return false;
	p.name = fields.value("name").toString().trimmed();
	p.bio  = fields.value("bio").toString();
	if (p.name.isEmpty() || p.name.size() > 32767
		|| p.name.compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) == 0 || p.name.contains(QChar::Null)
		|| p.bio.size() > 5000 || p.bio.contains(QChar::Null))
		return false;
	auto decoded = QByteArray::fromBase64Encoding(fields.value("avatar").toString().toLatin1(),
												  QByteArray::AbortOnBase64DecodingErrors);
	if (!decoded || !validAvatar(decoded.decoded))
		return false;
	if (fields.contains("banner")) {
		const auto banner = QByteArray::fromBase64Encoding(fields.value("banner").toString().toLatin1(),
														   QByteArray::AbortOnBase64DecodingErrors);
		if (!fields.value("banner").isString() || !banner
			|| (!banner.decoded.isEmpty() && !ServerAvatar::validProfileBanner(banner.decoded)))
			return false;
		p.banner = banner.decoded;
	}
	p.avatar = decoded.decoded;
	return true;
}
} // namespace

QByteArray ProfileArchive::encode(const LocalProfile &profile, const QString &password) {
	if (profile.name.trimmed().isEmpty()
		|| profile.name.trimmed().compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) == 0
		|| profile.name.contains(QChar::Null) || profile.bio.contains(QChar::Null) || profile.bio.size() > 5000
		|| (!profile.banner.isEmpty() && !ServerAvatar::validProfileBanner(profile.banner))
		|| password.contains(QChar::Null) || !CertWizard::validateCert(profile.certificate)
		|| !validAvatar(profile.avatar))
		return {};
	// Leave the wizard's private-key bag, chain, and localKeyID intact. Only
	// replace the certificate safe, keeping the new attribute inside it.
	const auto original = parse(CertWizard::exportCert(profile.certificate, password));
	if (!original)
		return {};
	Safes safes(PKCS12_unpack_authsafes(original.get()), freeSafes);
	if (!safes)
		return {};
	const auto pass    = password.toUtf8();
	const auto leaf    = profile.certificate.first.first().toDer();
	const auto payload = QJsonDocument(QJsonObject{ { "version", 1 },
													{ "name", profile.name },
													{ "bio", profile.bio },
													{ "banner", QString::fromLatin1(profile.banner.toBase64()) },
													{ "avatar", QString::fromLatin1(profile.avatar.toBase64()) } })
							 .toJson(QJsonDocument::Compact);
	for (int i = 0; i < sk_PKCS7_num(safes.get()); ++i) {
		auto *safe = sk_PKCS7_value(safes.get(), i);
		if (!PKCS7_type_is_encrypted(safe))
			continue;
		Bags bags(PKCS12_unpack_p7encdata(safe, pass.constData(), -1), freeBags);
		if (!bags)
			return {};
		for (int j = 0; j < sk_PKCS12_SAFEBAG_num(bags.get()); ++j) {
			auto *bag = sk_PKCS12_SAFEBAG_value(bags.get(), j);
			if (!matches(bag, leaf))
				continue;
			if (!PKCS12_add1_attr_by_txt(bag, profileOid, V_ASN1_OCTET_STRING,
										 reinterpret_cast< const unsigned char * >(payload.constData()),
										 static_cast< int >(payload.size())))
				return {};
			auto *replacement = PKCS12_pack_p7encdata(NID_aes_256_cbc, pass.constData(), -1, nullptr, 0,
													  PKCS12_DEFAULT_ITER, bags.get());
			if (!replacement)
				return {};
			sk_PKCS7_set(safes.get(), i, replacement);
			PKCS7_free(safe);
			Container output(PKCS12_add_safes(safes.get(), NID_pkcs7_data), PKCS12_free);
			if (!output
				|| !PKCS12_set_mac(output.get(), pass.constData(), -1, nullptr, 0, PKCS12_DEFAULT_ITER, EVP_sha256()))
				return {};
			const int length = i2d_PKCS12(output.get(), nullptr);
			if (length <= 0 || length > MaxBytes)
				return {};
			QByteArray bytes(length, Qt::Uninitialized);
			auto *cursor = reinterpret_cast< unsigned char * >(bytes.data());
			if (i2d_PKCS12(output.get(), &cursor) != length)
				return {};
			return bytes;
		}
	}
	return {};
}

ProfileArchive::Result ProfileArchive::decode(const QByteArray &bytes, const QString &password, LocalProfile &profile) {
	if (bytes.isEmpty() || bytes.size() > MaxBytes || password.contains(QChar::Null))
		return Result::Invalid;
	auto input = parse(bytes);
	if (!input)
		return Result::Invalid;
	LocalProfile draft;
	draft.certificate = CertWizard::importCert(bytes, password);
	if (!CertWizard::validateCert(draft.certificate))
		return Result::Locked;
	const auto leaf       = draft.certificate.first.first().toDer();
	const QByteArray pass = password.toUtf8();
	const char *key       = pass.constData();
	if (PKCS12_mac_present(input.get()) && !PKCS12_verify_mac(input.get(), key, -1)) {
		if (!pass.isEmpty() || !PKCS12_verify_mac(input.get(), nullptr, 0))
			return Result::Locked;
		key = nullptr;
	}
	Safes safes(PKCS12_unpack_authsafes(input.get()), freeSafes);
	std::unique_ptr< ASN1_OBJECT, decltype(&ASN1_OBJECT_free) > oid(OBJ_txt2obj(profileOid, 1), ASN1_OBJECT_free);
	if (!safes || !oid)
		return Result::Invalid;
	for (int i = 0; i < sk_PKCS7_num(safes.get()); ++i) {
		auto *safe = sk_PKCS7_value(safes.get(), i);
		Bags bags(PKCS7_type_is_encrypted(safe) ? PKCS12_unpack_p7encdata(safe, key, key ? -1 : 0)
												: PKCS12_unpack_p7data(safe),
				  freeBags);
		if (!bags)
			return Result::Invalid;
		for (int j = 0; j < sk_PKCS12_SAFEBAG_num(bags.get()); ++j) {
			auto *bag = sk_PKCS12_SAFEBAG_value(bags.get(), j);
			if (!matches(bag, leaf))
				continue;
			const auto *attrs = PKCS12_SAFEBAG_get0_attrs(bag);
			const int index   = X509at_get_attr_by_OBJ(attrs, oid.get(), -1);
			if (index < 0)
				continue;
			auto *attribute = X509at_get_attr(attrs, index);
			auto *value     = X509_ATTRIBUTE_get0_type(attribute, 0);
			if (!PKCS12_mac_present(input.get()) || !value || value->type != V_ASN1_OCTET_STRING
				|| !readFields(value->value.octet_string, draft))
				return Result::Invalid;
			profile = draft;
			return Result::Profile;
		}
	}
	profile = draft;
	return Result::Certificate;
}
