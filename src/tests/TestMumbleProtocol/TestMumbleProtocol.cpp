// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "MumbleProtocol.h"
#include "MumbleUDP.pb.h"
#include "Version.h"
#include "murmur/VideoStreams.h"
#include "VideoTransport.h"
#include "crypto/CryptStateOCB2.h"

#include <QObject>
#include <QtTest>

#include <cstring>
#include <span>
#include <sstream>
#include <string>

namespace Mumble {
namespace Protocol {
	// Add toString functions for use by QCOMPARE

	char *toString(const Mumble::Protocol::AudioData &data) {
		std::stringstream stream;
		stream << "{ payload: {" << static_cast< const void * >(data.payload.data()) << ", " << data.payload.size()
			   << "}, frameNumber: " << data.frameNumber << ", isLastFrame: " << data.isLastFrame
			   << ", senderSession: " << data.senderSession << ", targetOrContext: " << data.targetOrContext
			   << ", usedCodec: " << static_cast< int >(data.usedCodec)
			   << ", containsPositionalData: " << data.containsPositionalData;
		if (data.containsPositionalData) {
			stream << ", position: {";

			for (unsigned int i = 0; i < data.position.size(); ++i) {
				stream << data.position[i];

				if (i + 1 < data.position.size()) {
					stream << ", ";
				}
			}

			stream << "}";
		}
		stream << ", volumeAdjustment: " << data.volumeAdjustment.factor << " }";

		std::string str = stream.str();

		char *charArray = new char[str.size() + 1];

		std::strcpy(charArray, str.c_str());

		return charArray;
	}

	char *toString(const Mumble::Protocol::PingData &data) {
		std::stringstream stream;

		stream << "{ timestamp: " << data.timestamp
			   << ", requestAdditionalInformation: " << data.requestAdditionalInformation
			   << ", containsAdditionalInformation: " << data.containsAdditionalInformation
			   << ", userCount: " << data.userCount << ", maxUserCount: " << data.maxUserCount
			   << ", maxBandwidthPerUser: " << data.maxBandwidthPerUser << " }";

		std::string str = stream.str();

		char *charArray = new char[str.size() + 1];

		std::strcpy(charArray, str.c_str());

		return charArray;
	}


	template< Role role > class TestAudioEncoder : public UDPAudioEncoder< role > {
	public:
		using UDPAudioEncoder< role >::UDPAudioEncoder;

		// Expose these functions publicly for testing-purposes
		using UDPAudioEncoder< role >::getPreEncodedContext;
		using UDPAudioEncoder< role >::getPreEncodedVolumeAdjustment;
	};

} // namespace Protocol
} // namespace Mumble

template< Mumble::Protocol::Role encoderRole, Mumble::Protocol::Role decoderRole > void do_test_ping() {
	Mumble::Protocol::UDPPingEncoder< encoderRole > encoder;
	Mumble::Protocol::UDPDecoder< decoderRole > decoder;

	for (Version::full_t version :
		 { Version::fromComponents(1, 3, 0), Mumble::Protocol::PROTOBUF_INTRODUCTION_VERSION }) {
		qWarning("Using protocol version %s", Version::toString(Version::get()).toStdString().c_str());

		// Note: When the decoder is set to a version < PROTOBUF_INTRODUCTION_VERSION, it can decode pings in
		// either format
		encoder.setProtocolVersion(version);

		Mumble::Protocol::PingData data;
		data.timestamp = 42;

		// Regular connectivity ping
		auto encodedData = encoder.encodePingPacket(data);
		QVERIFY(decoder.decode(encodedData));

		QCOMPARE(decoder.getMessageType(), Mumble::Protocol::UDPMessageType::Ping);
		QCOMPARE(decoder.getPingData(), data);

		// Extended ping (request)
#ifdef _MSVC_LANG
#	pragma warning(push)
		// Disable warning about this if condition being constant
		// TODO: Use if constexpr as soon as we have moved to C++17 (or higher)
#	pragma warning(disable : 4127)
#endif
		if (decoderRole == Mumble::Protocol::Role::Server) {
#ifdef _MSVC_LANG
#	pragma warning(pop)
#endif
			QVERIFY(encoderRole == Mumble::Protocol::Role::Client);

			data.requestAdditionalInformation = true;

			encodedData = encoder.encodePingPacket(data);
			QVERIFY(decoder.decode(encodedData));

			QCOMPARE(decoder.getMessageType(), Mumble::Protocol::UDPMessageType::Ping);
			QCOMPARE(decoder.getPingData(), data);
		} else {
			QVERIFY(encoderRole == Mumble::Protocol::Role::Server);

			data.containsAdditionalInformation = true;
			data.userCount                     = 12;
			data.maxUserCount                  = 42;
			data.maxBandwidthPerUser           = 512;

			encodedData = encoder.encodePingPacket(data);
			QVERIFY(decoder.decode(encodedData));

			QCOMPARE(decoder.getMessageType(), Mumble::Protocol::UDPMessageType::Ping);
		}
	}
}

void printData(std::span< const Mumble::Protocol::byte > data) {
	QString str = "Data is: { ";
	for (Mumble::Protocol::byte current : data) {
		str += QString::number(static_cast< int >(current)) + " ";
	}
	str += " }";

	qDebug() << str;
}

template< Mumble::Protocol::Role encoderRole, Mumble::Protocol::Role decoderRole > void do_test_audio() {
	Mumble::Protocol::UDPAudioEncoder< encoderRole > encoder;
	Mumble::Protocol::UDPDecoder< decoderRole > decoder;

	std::string payloadData = "I am the payload";

	for (Version::full_t version :
		 { Version::fromComponents(1, 3, 0), Mumble::Protocol::PROTOBUF_INTRODUCTION_VERSION }) {
		Version::component_t major, minor, patch;
		Version::getComponents(major, minor, patch, version);
		qWarning("Using protocol version %d.%d.%d", major, minor, patch);

		encoder.setProtocolVersion(version);
		decoder.setProtocolVersion(version);

		Mumble::Protocol::AudioData data;
		data.payload = { reinterpret_cast< const Mumble::Protocol::byte * >(payloadData.c_str()), payloadData.size() };

		data.frameNumber            = 12;
		data.containsPositionalData = true;
		data.position               = { 3, 2, 1 };
		data.isLastFrame            = true;
		data.usedCodec              = Mumble::Protocol::AudioCodec::Opus;
		if (version >= Mumble::Protocol::PROTOBUF_INTRODUCTION_VERSION
			&& decoderRole == Mumble::Protocol::Role::Client) {
			// Transmitting volume adjustment is only supported in the new packet format
			// and only in the server->client direction
			data.volumeAdjustment = VolumeAdjustment::fromFactor(1.4f);
		}

#ifdef _MSVC_LANG
#	pragma warning(push)
		// Disable warning about this if condition being constant
		// TODO: Use if constexpr as soon as we have moved to C++17 (or higher)
#	pragma warning(disable : 4127)
#endif
		if (decoderRole == Mumble::Protocol::Role::Client) {
#ifdef _MSVC_LANG
#	pragma warning(pop)
#endif
			QVERIFY(encoder.getRole() == Mumble::Protocol::Role::Server);

			data.targetOrContext = Mumble::Protocol::AudioContext::SHOUT;
			data.senderSession   = 42;
		} else {
			QVERIFY(encoder.getRole() == Mumble::Protocol::Role::Client);

			data.targetOrContext = Mumble::Protocol::ReservedTargetIDs::SERVER_LOOPBACK;
		}

		auto encodedData = encoder.encodeAudioPacket(data);
		QVERIFY(!encodedData.empty());

		QVERIFY(decoder.decode(encodedData));

		QCOMPARE(decoder.getMessageType(), Mumble::Protocol::UDPMessageType::Audio);
		QCOMPARE(decoder.getAudioData(), data);

		qWarning() << "Partial re-encoding";

		// Re-encode fields from the "variable" part
		data.targetOrContext = Mumble::Protocol::AudioContext::LISTEN;
		if (version >= Mumble::Protocol::PROTOBUF_INTRODUCTION_VERSION
			&& decoderRole == Mumble::Protocol::Role::Client) {
			data.volumeAdjustment = VolumeAdjustment::fromFactor(0.9f);
		}

		encodedData = encoder.updateAudioPacket(data);
		QVERIFY(!encodedData.empty());

		QVERIFY(decoder.decode(encodedData));

		QCOMPARE(decoder.getMessageType(), Mumble::Protocol::UDPMessageType::Audio);
		QCOMPARE(decoder.getAudioData(), data);

		qWarning() << "Removing positional data";
		// Update the audio packet to no longer contain positional data.
		data.containsPositionalData = false;
		data.targetOrContext        = Mumble::Protocol::AudioContext::NORMAL;

		encoder.dropPositionalData();

		encodedData = encoder.updateAudioPacket(data);
		QVERIFY(!encodedData.empty());

		QVERIFY(decoder.decode(encodedData));

		QCOMPARE(decoder.getMessageType(), Mumble::Protocol::UDPMessageType::Audio);
		QCOMPARE(decoder.getAudioData(), data);
	}
}

class TestMumbleProtocol : public QObject {
	Q_OBJECT
private slots:
	void coalescesConcurrentKeyframeRequests() {
		VideoStreams streams;
		const auto id = streams.publish(1, 0, VideoStreams::Source::Display, 1280, 720);
		QVERIFY(id && streams.subscribe(*id, 2, 0));
		auto *stream = streams.find(*id);
		const auto now = std::chrono::steady_clock::now();
		QVERIFY(stream->requestKeyframe(now));
		QVERIFY(!stream->requestKeyframe(now));
		QVERIFY(streams.subscribe(*id, 3, 0));
		QVERIFY(!stream->requestKeyframe(now));
		QVERIFY(stream->requestKeyframe(now + std::chrono::milliseconds(250)));
		streams.unsubscribe(*id, 2);
		streams.unsubscribe(*id, 3);
		QVERIFY(streams.subscribe(*id, 2, 0));
		QVERIFY(stream->requestKeyframe(now + std::chrono::milliseconds(251)));
	}

	void videoProbeExpiresFromSendTime() {
		const auto timeout = VideoTransport::ProbeTimeoutUs;
		QVERIFY(VideoTransport::freshProbe(timeout, 1));
		QVERIFY(!VideoTransport::freshProbe(timeout, 0));
		QVERIFY(!VideoTransport::freshProbe(1, 2));
	}

	void encryptedVideoDatagramPreservesFragment() {
		CryptStateOCB2 sender, receiver;
		sender.genKey();
		receiver.setKey(sender.getRawKey(), sender.getDecryptIV(), sender.getEncryptIV());
		MumbleUDP::VideoFragment fragment;
		fragment.set_stream_id(42);
		fragment.set_frame_number(123456);
		fragment.set_fragment_count(2);
		fragment.set_keyframe(true);
		fragment.set_payload(std::string(VideoLimits::FragmentBytes, 'x'));
		std::vector< unsigned char > plain(1 + fragment.ByteSizeLong());
		plain.front() = Mumble::Protocol::VIDEO_FRAGMENT_PREFIX;
		QVERIFY(fragment.SerializeToArray(plain.data() + 1, static_cast< int >(plain.size() - 1)));
		std::vector< unsigned char > wire(plain.size() + 4);
		QVERIFY(wire.size() <= Mumble::Protocol::MAX_UDP_PACKET_SIZE);
		QVERIFY(sender.encrypt(plain.data(), wire.data(), static_cast< unsigned int >(plain.size())));
		std::vector< unsigned char > received(plain.size());
		QVERIFY(receiver.decrypt(wire.data(), received.data(), static_cast< unsigned int >(wire.size())));
		QCOMPARE(received, plain);
		MumbleUDP::VideoFragment decoded;
		QVERIFY(decoded.ParseFromArray(received.data() + 1, static_cast< int >(received.size() - 1)));
		QCOMPARE(decoded.payload(), fragment.payload());
	}

	void videoTunnelPreservesDatagram() {
		const QByteArray datagram = QByteArray::fromHex("7f01020300");
		const auto wire = VideoTransport::tunnel(datagram.constData(), static_cast< int >(datagram.size()));
		QCOMPARE(wire, QByteArray::fromHex("0001000000057f01020300"));
	}

	void videoCatalogReleasesSlotsWithoutReusingIds() {
		VideoStreams streams;
		for (int owner = 1; owner <= VideoLimits::MaxStreams; ++owner)
			QVERIFY(streams.publish(static_cast< std::uint32_t >(owner), 4, VideoStreams::Source::Camera, 640, 360));
		QVERIFY(!streams.publish(1, 4, VideoStreams::Source::Display, 1280, 720));
		QVERIFY(streams.stop(1, 1));
		const auto replacement = streams.publish(1, 4, VideoStreams::Source::Display, 1280, 720);
		QVERIFY(replacement);
		QVERIFY(*replacement > VideoLimits::MaxStreams);
		QVERIFY(!streams.find(1));
	}

	void videoBurstIncludesFragmentOverhead() {
		QVERIFY(VideoLimits::fitsBurst(59968, true));
		QVERIFY(!VideoLimits::fitsBurst(59969, true));
		QVERIFY(VideoLimits::fitsBurst(92160, false));
		QVERIFY(!VideoLimits::fitsBurst(92161, false));
		QVERIFY(!VideoLimits::fitsBurst(0, false));
	}

	void videoFragmentHeadersMatchPublication() {
		const std::uint8_t keyframe[] = { 0, 0, 0, 0x9d, 0x01, 0x2a, 0x80, 0x02, 0x68, 0x01 };
		QVERIFY(VideoLimits::validFrameHeader(keyframe, true, 640, 360));
		QVERIFY(!VideoLimits::validFrameHeader(keyframe, false, 640, 360));
		QVERIFY(!VideoLimits::validFrameHeader(keyframe, true, 1280, 720));
		QVERIFY(VideoLimits::validFragment(0, 2, 960));
		QVERIFY(!VideoLimits::validFragment(0, 2, 959));
		QVERIFY(!VideoLimits::validFragment(1, 1, 1));
		QVERIFY(VideoLimits::validFragment(0, 96, 960));
		QVERIFY(!VideoLimits::validFragment(0, 97, 960));
	}

	void expiredTcpVideoCannotResume() {
		TcpVideoFrame frame;
		const auto start = TcpVideoFrame::Clock::now();
		QVERIFY(frame.add(1, 0, 2, "first", 0, start).isEmpty());
		QVERIFY(frame.add(1, 1, 2, "late", 0, frame.deadline()).isEmpty());
		QVERIFY(frame.add(1, 0, 2, "retry", 0, frame.deadline()).isEmpty());
		QCOMPARE(frame.add(2, 0, 1, "fresh", 0, frame.deadline()), QByteArray("fresh"));
	}

	void rejectsInconsistentKeyframeFlags() {
		TcpVideoFrame frame;
		const auto now = TcpVideoFrame::Clock::now();
		QVERIFY(frame.add(1, 1, 2, "tail", 0, now, false).isEmpty());
		QVERIFY(frame.add(1, 0, 2, "head", 0, now, true).isEmpty());
		QVERIFY(frame.add(1, 0, 2, "head", 0, now, false).isEmpty());
		QCOMPARE(frame.add(2, 0, 1, "next", 0, now, true), QByteArray("next"));
	}

	void tcpVideoAdmitsOnlyCompleteFrames() {
		TcpVideoFrame frame;
		QVERIFY(frame.add(1, 1, 2, "last").isEmpty());
		QVERIFY(frame.add(1, 1, 2, "duplicate").isEmpty());
		QCOMPARE(frame.add(1, 0, 2, "first"), QByteArray("firstlast"));
		QVERIFY(frame.add(1, 0, 1, "late").isEmpty());
		QVERIFY(frame.add(2, 0, 2, QByteArray(TcpVideoFrame::MaxBytes, 'x')).isEmpty());
		QVERIFY(frame.add(2, 1, 2, "oversized").isEmpty());
		QCOMPARE(frame.add(3, 0, 1, "fresh"), QByteArray("fresh"));
	}

	void tcpFramesCannotCrossSubscriptionChanges() {
		VideoStreams streams;
		const auto id = streams.publish(1, 4, VideoStreams::Source::Camera, 640, 360);
		QVERIFY(id && streams.subscribe(*id, 2, 4));
		auto *stream = streams.find(*id);
		const auto initial = stream->viewers.at(2);
		QVERIFY(stream->tcp.add(1, 0, 2, "first", streams.generation()).isEmpty());
		streams.unsubscribe(*id, 2);
		QVERIFY(streams.subscribe(*id, 2, 4));
		QVERIFY(!streams.currentSubscription(*id, 2, initial));
		QCOMPARE(stream->tcp.add(1, 1, 2, "last", streams.generation()), QByteArray("firstlast"));
		QVERIFY(!stream->tcp.accepts(stream->viewers.at(2)));
		QCOMPARE(stream->tcp.add(2, 0, 1, "fresh", streams.generation()), QByteArray("fresh"));
		QVERIFY(stream->tcp.accepts(stream->viewers.at(2)));
	}

	void videoSubscriptionsFollowChannelMembership() {
		VideoStreams streams;
		const auto camera = streams.publish(1, 4, VideoStreams::Source::Camera, 640, 360);
		const auto screen = streams.publish(1, 4, VideoStreams::Source::Display, 1280, 720);
		QVERIFY(camera && screen);
		QVERIFY(!streams.subscribe(*camera, 1, 4));
		QVERIFY(!streams.subscribe(*camera, 2, 5));
		QVERIFY(streams.subscribe(*camera, 2, 4));
		QVERIFY(streams.subscribe(*screen, 2, 4));
		QVERIFY(!streams.stop(*screen, 2));
		QCOMPARE(streams.selectedStream(2), *screen);
		streams.unsubscribe(*screen, 2);
		QCOMPARE(streams.selectedStream(2), *camera);
		QVERIFY(streams.subscribe(*screen, 2, 4));
		QVERIFY(streams.stop(*screen, 1));
		QCOMPARE(streams.selectedStream(2), *camera);
		streams.revoke(2);
		QVERIFY(streams.find(*camera)->viewers.empty());
		QCOMPARE(streams.selectedStream(2), 0u);
		QVERIFY(streams.subscribe(*camera, 2, 4));
		streams.revoke(1);
		QVERIFY(!streams.find(*camera));
		QCOMPARE(streams.selectedStream(2), 0u);
	}

	void revokingPublicationsPreservesPlayback() {
		VideoStreams streams;
		const auto camera = streams.publish(1, 4, VideoStreams::Source::Camera, 640, 360);
		const auto screen = streams.publish(2, 4, VideoStreams::Source::Display, 1280, 720);
		QVERIFY(camera && screen);
		QVERIFY(streams.subscribe(*camera, 2, 4));
		QVERIFY(streams.subscribe(*screen, 1, 4));
		QCOMPARE(streams.revokePublications(1).size(), 1u);
		QVERIFY(!streams.find(*camera));
		QCOMPARE(streams.selectedStream(2), 0u);
		QCOMPARE(streams.selectedStream(1), *screen);
		QVERIFY(streams.find(*screen)->viewers.contains(1));
	}

	void videoSubscriptionsAreBounded() {
		VideoStreams streams;
		for (unsigned int owner = 1; owner <= 17; ++owner) {
			const auto id = streams.publish(owner, 4, VideoStreams::Source::Camera, 640, 360);
			QVERIFY(id);
			QCOMPARE(streams.subscribe(*id, 18, 4), owner <= 16);
		}
		QVERIFY(streams.subscribe(1, 18, 4));
		streams.unsubscribe(1, 18);
		QVERIFY(streams.subscribe(17, 18, 4));
	}

	void test_ping_client_to_server() {
		do_test_ping< Mumble::Protocol::Role::Client, Mumble::Protocol::Role::Server >();
	}

	void test_ping_server_to_client() {
		do_test_ping< Mumble::Protocol::Role::Server, Mumble::Protocol::Role::Client >();
	}

	void test_audio_client_to_server() {
		do_test_audio< Mumble::Protocol::Role::Client, Mumble::Protocol::Role::Server >();
	}

	void test_audio_server_to_client() {
		do_test_audio< Mumble::Protocol::Role::Server, Mumble::Protocol::Role::Client >();
	}

	void test_preEncode_audio_context() {
		Mumble::Protocol::TestAudioEncoder< Mumble::Protocol::Role::Server > encoder;

		MumbleUDP::Audio msg;
		std::vector< Mumble::Protocol::byte > buffer;

		for (Mumble::Protocol::audio_context_t currentContext = Mumble::Protocol::AudioContext::BEGIN;
			 currentContext < Mumble::Protocol::AudioContext::END; currentContext++) {
			std::span< const Mumble::Protocol::byte > snippet = encoder.getPreEncodedContext(currentContext);

			QVERIFY2(!snippet.empty(), "Unable to find pre-encoded snippet for audio context");

			msg.set_context(currentContext);

#if GOOGLE_PROTOBUF_VERSION >= 3002000
			// ByteSizeLong() was introduced in Protobuf v3.2 as a replacement for ByteSize()
			buffer.resize(msg.ByteSizeLong());
#else
			buffer.resize(msg.ByteSize());
#endif
			QVERIFY(msg.SerializeWithCachedSizesToArray(buffer.data()) == buffer.data() + buffer.size());

			QCOMPARE(snippet.size(), buffer.size());
			QVERIFY2(std::equal(snippet.begin(), snippet.end(), buffer.begin()), "Pre-encoded snippet is incorrect");
		}

		// Ensure that an unknown context yields an empty span
		QVERIFY(encoder.getPreEncodedContext(Mumble::Protocol::AudioContext::END).empty());
	}

	void test_preEncode_volume_adjustments() {
		Mumble::Protocol::TestAudioEncoder< Mumble::Protocol::Role::Server > encoder;

		MumbleUDP::Audio msg;

		constexpr int MIN = -60;
		constexpr int MAX = 30;

		for (int currentAdjustment = MIN; currentAdjustment <= MAX; ++currentAdjustment) {
			msg.Clear();

			std::span< const Mumble::Protocol::byte > snippet =
				encoder.getPreEncodedVolumeAdjustment(VolumeAdjustment::fromDBAdjustment(currentAdjustment));

			QVERIFY2(!snippet.empty(), "Unable to find pre-encoded snippet for volume adjustment");

			QVERIFY(msg.ParseFromArray(snippet.data(), static_cast< int >(snippet.size())));

			// This will perform a fuzzy-compare
			QCOMPARE(msg.volume_adjustment(), std::pow(2.0f, static_cast< float >(currentAdjustment) / 6.0f));
		}

		// Ensure that an unknown/unexpected volume adjustment yields an empty span
		QVERIFY(encoder.getPreEncodedVolumeAdjustment(VolumeAdjustment::fromDBAdjustment(MIN - 1)).empty());
		// We only expect pre-encoded values for integer dB adjustments
		QVERIFY(encoder.getPreEncodedVolumeAdjustment(VolumeAdjustment(std::pow(2.0f, (MAX + 0.5f) / 6.0f))).empty());
	}
};

QTEST_MAIN(TestMumbleProtocol)
#include "TestMumbleProtocol.moc"
