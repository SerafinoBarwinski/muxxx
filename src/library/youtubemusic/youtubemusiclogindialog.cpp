#include "library/youtubemusic/youtubemusiclogindialog.h"

#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include "library/youtubemusic/youtubemusicparser.h"
#include "library/youtubemusic/youtubemusicservice.h"
#include "moc_youtubemusiclogindialog.cpp"

namespace {

const QString kYouTubeMusicUrl = QStringLiteral("https://music.youtube.com");

} // namespace

YoutubeMusicLoginDialog::YoutubeMusicLoginDialog(
        YoutubeMusicService* pService,
        QWidget* pParent)
        : QDialog(pParent),
          m_pService(pService) {
    setWindowTitle(tr("Log in to YouTube Music"));
    setMinimumWidth(560);

    auto* pLayout = new QVBoxLayout(this);

    const QString instructions = tr(
            "YouTube Music does not offer a public API. Muxxx uses the "
            "interfaces of the website with the cookies of your signed in "
            "session.\n"
            "\n"
            "1. Click \"Open YouTube Music in your browser\" and sign in.\n"
            "2. Open the developer tools (F12) and select the Network tab.\n"
            "3. Reload the page.\n"
            "4. Select a request to music.youtube.com, e.g. \"browse\".\n"
            "5. Copy the value of the \"Cookie\" request header.\n"
            "6. Paste it below and click \"Log in\".\n"
            "\n"
            "Alternatively, import a cookies.txt file in Netscape format, "
            "e.g. created by a browser extension that exports cookies.\n"
            "\n"
            "Note: Unofficial clients are against Google's Terms of Service. "
            "Google may restrict or block your session or account. The "
            "cookies are stored unencrypted in your Muxxx settings. No "
            "streams that require a YouTube Premium subscription are used.");
    m_pInstructionsLabel = new QLabel(instructions, this);
    m_pInstructionsLabel->setWordWrap(true);
    pLayout->addWidget(m_pInstructionsLabel);

    m_pCookieEdit = new QPlainTextEdit(this);
    m_pCookieEdit->setPlaceholderText(
            tr("Paste the Cookie request header here..."));
    m_pCookieEdit->setMinimumHeight(110);
    pLayout->addWidget(m_pCookieEdit);

    m_pStatusLabel = new QLabel(this);
    m_pStatusLabel->setWordWrap(true);
    pLayout->addWidget(m_pStatusLabel);

    auto* pButtonLayout = new QHBoxLayout();

    auto* pOpenYouTubeButton =
            new QPushButton(tr("Open YouTube Music in your browser"), this);
    connect(pOpenYouTubeButton,
            &QPushButton::clicked,
            this,
            &YoutubeMusicLoginDialog::slotOpenYouTubeMusic);
    pButtonLayout->addWidget(pOpenYouTubeButton);

    m_pImportButton = new QPushButton(tr("Import cookies.txt..."), this);
    connect(m_pImportButton,
            &QPushButton::clicked,
            this,
            &YoutubeMusicLoginDialog::slotImportCookiesFile);
    pButtonLayout->addWidget(m_pImportButton);

    pButtonLayout->addStretch();

    m_pLoginButton = new QPushButton(tr("Log in"), this);
    m_pLoginButton->setDefault(true);
    connect(m_pLoginButton,
            &QPushButton::clicked,
            this,
            &YoutubeMusicLoginDialog::slotLogin);
    pButtonLayout->addWidget(m_pLoginButton);

    m_pCancelButton = new QPushButton(tr("Cancel"), this);
    connect(m_pCancelButton, &QPushButton::clicked, this, &QDialog::reject);
    pButtonLayout->addWidget(m_pCancelButton);

    pLayout->addLayout(pButtonLayout);

    connect(m_pService,
            &YoutubeMusicService::loginSucceeded,
            this,
            &YoutubeMusicLoginDialog::slotLoginSucceeded);
    connect(m_pService,
            &YoutubeMusicService::loginFailed,
            this,
            &YoutubeMusicLoginDialog::slotLoginFailed);
}

YoutubeMusicLoginDialog::~YoutubeMusicLoginDialog() = default;

QHash<QString, QString> YoutubeMusicLoginDialog::collectCookiesFromText() const {
    const QString text = m_pCookieEdit->toPlainText().trimmed();
    if (text.isEmpty()) {
        return QHash<QString, QString>();
    }
    QHash<QString, QString> cookies = YoutubeMusicParser::parseCookieHeader(text);
    if (cookies.isEmpty()) {
        cookies = YoutubeMusicParser::parseNetscapeCookies(text);
    }
    return cookies;
}

void YoutubeMusicLoginDialog::slotLogin() {
    if (m_loggingIn) {
        return;
    }
    const QHash<QString, QString> cookies = collectCookiesFromText();
    if (cookies.isEmpty()) {
        m_pStatusLabel->setText(tr(
                "No cookies were found. Paste the value of the Cookie "
                "request header or import a cookies.txt file."));
        return;
    }
    slotSetBusy(true);
    m_pStatusLabel->setText(tr("Checking the session with YouTube Music..."));
    m_pService->login(cookies);
}

void YoutubeMusicLoginDialog::slotImportCookiesFile() {
    const QString filePath = QFileDialog::getOpenFileName(
            this,
            tr("Import cookies.txt"),
            QString(),
            tr("Cookie files (*.txt);;All files (*)"));
    if (filePath.isEmpty()) {
        return;
    }
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        m_pStatusLabel->setText(tr("The file could not be read."));
        return;
    }
    const QString contents = QString::fromUtf8(file.readAll());
    QHash<QString, QString> cookies = YoutubeMusicParser::parseNetscapeCookies(contents);
    if (cookies.isEmpty()) {
        cookies = YoutubeMusicParser::parseCookieHeader(contents);
    }
    if (cookies.isEmpty()) {
        m_pStatusLabel->setText(tr(
                "No cookies for youtube.com were found in the file."));
        return;
    }
    slotSetBusy(true);
    m_pStatusLabel->setText(tr("Checking the session with YouTube Music..."));
    m_pService->login(cookies);
}

void YoutubeMusicLoginDialog::slotOpenYouTubeMusic() {
    QDesktopServices::openUrl(QUrl(kYouTubeMusicUrl));
}

void YoutubeMusicLoginDialog::slotLoginSucceeded(const QString& accountName) {
    slotSetBusy(false);
    QString message = tr("Logged in.");
    if (!accountName.isEmpty()) {
        message = tr("Logged in as %1.").arg(accountName);
    }
    m_pStatusLabel->setText(message);
    accept();
}

void YoutubeMusicLoginDialog::slotLoginFailed(const QString& reason) {
    slotSetBusy(false);
    m_pStatusLabel->setText(tr("Login failed.") + QLatin1Char(' ') + reason);
}

void YoutubeMusicLoginDialog::slotSetBusy(bool busy) {
    m_loggingIn = busy;
    m_pLoginButton->setEnabled(!busy);
    m_pImportButton->setEnabled(!busy);
    m_pCookieEdit->setEnabled(!busy);
    m_pCancelButton->setEnabled(!busy);
}
