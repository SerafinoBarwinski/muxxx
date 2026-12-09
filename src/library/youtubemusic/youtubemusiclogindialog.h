#pragma once

#include <QDialog>
#include <QHash>
#include <QString>

class QLabel;
class QPlainTextEdit;
class QPushButton;

class YoutubeMusicService;

// Log in to YouTube Music with the cookies of a signed in browser session.
class YoutubeMusicLoginDialog final : public QDialog {
    Q_OBJECT

  public:
    explicit YoutubeMusicLoginDialog(
            YoutubeMusicService* pService,
            QWidget* pParent = nullptr);
    ~YoutubeMusicLoginDialog() override;

  private slots:
    void slotLogin();
    void slotImportCookiesFile();
    void slotOpenYouTubeMusic();
    void slotLoginSucceeded(const QString& accountName);
    void slotLoginFailed(const QString& reason);
    void slotSetBusy(bool busy);

  private:
    QHash<QString, QString> collectCookiesFromText() const;

    YoutubeMusicService* const m_pService;
    QLabel* m_pInstructionsLabel;
    QPlainTextEdit* m_pCookieEdit;
    QLabel* m_pStatusLabel;
    QPushButton* m_pLoginButton;
    QPushButton* m_pImportButton;
    QPushButton* m_pCancelButton;
    bool m_loggingIn = false;
};
