// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>
#include <functional>
class Receiver;
class Scanner;
class Bookmarks;
class EspSpectrum;
class PacketCapture;
class QNetworkReply;
// Plain-language help that can operate the receivers. It talks to the Claude
// Messages API only when the user sends something, and only reports what the
// app's own measurements and decoders returned through tool calls. It can
// tune, listen, scan and record; it cannot transmit, flash firmware, switch
// antenna power or drive GPIO pins.
class Assistant : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool configured READ configured NOTIFY changed)
    Q_PROPERTY(QString keySource READ keySource NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)
    Q_PROPERTY(QString model READ model WRITE setModel NOTIFY changed)
    Q_PROPERTY(QVariantList models READ models CONSTANT)
    Q_PROPERTY(QString effort READ effort WRITE setEffort NOTIFY changed)
    Q_PROPERTY(bool sendPictures READ sendPictures WRITE setSendPictures NOTIFY changed)
    Q_PROPERTY(double sessionCost READ sessionCost NOTIFY changed)
    Q_PROPERTY(double totalCost READ totalCost NOTIFY changed)
    Q_PROPERTY(qint64 sessionTokens READ sessionTokens NOTIFY changed)
public:
    // configDirectory holds the saved key file; empty disables key storage and
    // the environment lookup (used by --check so it never touches credentials).
    Assistant(Receiver *radio, Scanner *scanner, Bookmarks *bookmarks, EspSpectrum *esp, PacketCapture *capture,
              const QString &configDirectory, QObject *parent = nullptr);
    bool configured() const { return !m_key.isEmpty(); }
    QString keySource() const { return m_keySource; }
    bool busy() const { return m_busy; }
    QString status() const { return m_status; }
    QVariantList messages() const { return m_messages; }
    QString model() const { return m_model; }
    QVariantList models() const;
    QString effort() const { return m_effort; }
    bool sendPictures() const { return m_sendPictures; }
    double sessionCost() const { return m_sessionCost; }
    double totalCost() const { return m_totalCost; }
    qint64 sessionTokens() const { return m_sessionTokens; }
    void setModel(const QString &model);
    void setEffort(const QString &effort);
    void setSendPictures(bool on);
    // Tests point this at a local stand-in server; the application never changes it.
    void setEndpoint(const QUrl &url) { m_endpoint = url; }
    void setApiKeyForTesting(const QByteArray &key) { m_key = key; m_keySource = "test"; emit changed(); }
    // Supplies the spectrum picture ("rtl" or "esp") exactly as displayed.
    void setImageSource(std::function<QImage(const QString &)> source) { m_imageSource = std::move(source); }
    Q_INVOKABLE void ask(const QString &text);
    Q_INVOKABLE void identify();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clear();
    Q_INVOKABLE bool saveKey(const QString &key);
    Q_INVOKABLE void forgetKey();
signals:
    void changed();
    void messagesChanged();
    void viewRequested(const QString &view);
private:
    using Done = std::function<void(const QJsonArray &content, bool isError)>;
    void loadKey();
    void send();
    void received(QNetworkReply *reply);
    void runTools(const QJsonArray &content);
    void runTool(const QString &name, const QJsonObject &input, Done done);
    void note(const QString &role, const QString &text);
    void finish(const QString &status);
    void account(const QJsonObject &usage, const QString &servedBy);
    void later(int ms, std::function<void()> action);
    QJsonObject radioState() const;
    static QJsonArray toolDefinitions();
    static QString systemPrompt();
    QPointer<Receiver> m_radio;
    QPointer<Scanner> m_scanner;
    QPointer<Bookmarks> m_bookmarks;
    QPointer<EspSpectrum> m_esp;
    QPointer<PacketCapture> m_capture;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    std::function<QImage(const QString &)> m_imageSource;
    QUrl m_endpoint{"https://api.anthropic.com/v1/messages"};
    QString m_configDirectory, m_keySource, m_status = "Ask a question or tell the radio what to do", m_model = "claude-opus-5-5", m_effort = "medium";
    QByteArray m_key;
    QJsonArray m_history;
    QVariantList m_messages;
    double m_sessionCost = 0, m_totalCost = 0;
    qint64 m_sessionTokens = 0;
    int m_turns = 0, m_retries = 0, m_generation = 0;
    bool m_busy = false, m_sendPictures = true;
};
