#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>
#include <QIcon>
#include <QPainter>
#include <QProcess>
#include <QSize>
#include <QSystemTrayIcon>
#include <QTimer>

#if !defined(Q_OS_LINUX)
#error "scriptable_tray is supported only on Linux."
#endif

namespace {

QIcon makeDefaultIcon()
{
    QIcon icon;
    const QList<int> sizes{16, 22, 24, 32, 48, 64, 128};

    for (const int size : sizes) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);

        const QRectF bounds(1.5, 1.5, size - 3.0, size - 3.0);
        painter.setBrush(QColor(43, 108, 176));
        painter.setPen(QPen(QColor(18, 52, 86), qMax(1, size / 16)));
        painter.drawEllipse(bounds);

        QFont font = painter.font();
        font.setBold(true);
        font.setPixelSize(qMax(12, static_cast<int>(size * 0.78)));
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(pixmap.rect(), Qt::AlignCenter, QStringLiteral("?"));

        icon.addPixmap(pixmap);
    }

    return icon;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("scriptable_tray"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));
    QApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Programmable Qt system tray action runner."));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption iconOption(
        QStringLiteral("icon"),
        QStringLiteral("Path to a tray icon file. Uses a built-in question-mark icon when omitted."),
        QStringLiteral("path"));
    QCommandLineOption actionOption(
        QStringLiteral("action"),
        QStringLiteral("Optional command to run after clicking the tray icon."),
        QStringLiteral("command"));

    parser.addOption(iconOption);
    parser.addOption(actionOption);
    parser.process(app);

    const QString action = parser.value(actionOption).trimmed();

    QIcon icon = makeDefaultIcon();
    if (parser.isSet(iconOption)) {
        const QString iconPath = parser.value(iconOption);
        const QFileInfo iconFile(iconPath);
        if (!iconFile.exists() || !iconFile.isReadable()) {
            qCritical("Could not read icon: %s", qPrintable(iconPath));
        }
        else {
            QIcon customIcon(iconPath);
            if (customIcon.pixmap(QSize(64, 64)).isNull()) {
                qCritical("Could not load icon: %s", qPrintable(iconPath));
            }
            else icon = customIcon;
        }
    }

    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        qCritical("No system tray is available.");
        return 1;
    }

    QSystemTrayIcon trayIcon(icon);
    trayIcon.setToolTip(QStringLiteral("scriptable_tray"));

    bool actionStarted = false;
    QObject::connect(&trayIcon, &QSystemTrayIcon::activated, &app,
        [&](QSystemTrayIcon::ActivationReason reason) {
            if (actionStarted || reason == QSystemTrayIcon::Unknown) {
                return;
            }

            actionStarted = true;
            if (!action.isEmpty()) {
                const bool started = QProcess::startDetached(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), action});
                if (!started) {
                    qCritical("Could not start action.");
                }
            }
            trayIcon.hide();
            QTimer::singleShot(0, &app, &QCoreApplication::quit);
        });

    trayIcon.show();

    return app.exec();
}
