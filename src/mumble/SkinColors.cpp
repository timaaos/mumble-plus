// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "SkinColors.h"

#include <QDirIterator>
#include <QPainter>
#include <QSettings>
#include <QTemporaryDir>
#include <map>

namespace SkinColors {
void configure(QStringList &paths, const QString &style) {
	static std::map< QString, QTemporaryDir > generated;
	const QString bundled = QLatin1String(":/themes/Default");
	QSettings ini(paths.first() + QLatin1String("/theme.ini"), QSettings::IniFormat);
	const QString group = paths.first() == bundled ? style.toLower() : style;
	ini.beginGroup(group.isEmpty() ? QLatin1String("system") : group);
	auto read = [&](const char *name, const char *fallback) {
		const QColor value(ini.value(QLatin1String(name)).toString());
		return value.isValid() ? value : QColor(QLatin1String(fallback));
	};
	window     = QColor(ini.value(QLatin1String("panel")).toString());
	icon       = read("icon", "#44a3f2");
	idle       = read("avatar", "#34a853");
	speaking   = read("speaking", "#44a3f2");
	whisper    = read("whisper", "#9b59b6");
	shout      = read("shout", "#fbbc05");
	muted      = read("muted", "#7a7a7a");
	alert      = read("alert", "#ea4335");
	foreground = read("avatarText", "#ffffff");
	if (!ini.contains(QLatin1String("icon"))) {
		return;
	}
	// Keep the skin: lookup used by Designer actions, settings pages and the tray.
	// Only bundled files provide paths and input bytes. A skin's own files win.
	// QIcon loads SVGs lazily, including icons retained across theme changes.
	const auto [entry, created] = generated.try_emplace(paths.first() + QLatin1Char('\n') + group);
	auto &output = entry->second;
	if (!output.isValid()) {
		return;
	}
	paths.insert(paths.first() == bundled ? 0 : 1, output.path());
	if (!created)
		return;
	QDirIterator it(bundled, { QLatin1String("*.svg"), QLatin1String("config_*.png") }, QDir::Files,
					QDirIterator::Subdirectories);
	while (it.hasNext()) {
		const QString source = it.next();
		const QString name   = source.mid(bundled.size() + 1);
		if (name.startsWith(QLatin1String("theme_")) || name.startsWith(QLatin1String("layout_"))
			|| name.endsWith(QLatin1String(".preview.svg")) || name == QLatin1String("mumble.svg")) {
			continue;
		}
		const QString target = output.filePath(name);
		QDir().mkpath(QFileInfo(target).absolutePath());
		if (name.endsWith(QLatin1String(".png"))) {
			QImage image(source);
			if (!image.isNull()) {
				QPainter painter(&image);
				painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
				painter.fillRect(image.rect(), icon);
				painter.end();
				image.save(target);
			}
			continue;
		}
		QFile file(source);
		if (!file.open(QIODevice::ReadOnly)) {
			continue;
		}
		QByteArray svg     = file.readAll();
		const bool warning = name.startsWith(QLatin1String("muted_")) || name.startsWith(QLatin1String("deafened_"))
							 || name.endsWith(QLatin1String("-muted.svg"));
		const auto tint = [&](const QByteArray &from, QColor to) {
			if (warning)
				to = alert;
			svg.replace(from.toUpper(), to.name().toLatin1());
			svg.replace(from.toLower(), to.name().toLatin1());
		};
		tint("#44a3f2", name == QLatin1String("talking_on.svg") ? speaking : icon);
		tint("#34a853", name == QLatin1String("talking_off.svg") ? idle : icon);
		tint("#ea4335", alert);
		tint("#ff3e3e", alert);
		if (warning) {
			tint("#f38f16", alert);
			// The original artwork dims its fills, reducing contrast on selected rows.
			svg.replace("opacity=\"0.85\"", "opacity=\"1\"");
			svg.replace("opacity=\"0.9\"", "opacity=\"1\"");
			svg.replace("fill-opacity:0.898039", "fill-opacity:1");
		}
		tint("#13a354", icon);
		tint("#f7b219", icon);
		tint("#9b59b6", whisper);
		tint("#fbbc05", name == QLatin1String("Information_icon.svg") ? icon : shout);
		tint("#7a7a7a", muted);
		QFile dest(target);
		if (dest.open(QIODevice::WriteOnly)) {
			dest.write(svg);
		}
	}
}

QIcon serverBadge(const QString &title) {
	QPixmap badge(80, 80);
	badge.fill(Qt::transparent);
	QPainter painter(&badge);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	painter.setBrush(icon);
	painter.drawRoundedRect(badge.rect(), 16, 16);
	QFont font = painter.font();
	font.setPixelSize(44);
	font.setBold(true);
	painter.setFont(font);
	painter.setPen(icon.lightness() > 145 ? Qt::black : Qt::white);
	painter.drawText(badge.rect(), Qt::AlignCenter, title.trimmed().left(1).toUpper());
	painter.end();
	return QIcon(badge);
}
} // namespace SkinColors
