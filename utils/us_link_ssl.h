/**
 * @file us_link_ssl.h
 * @brief Defines the Link class for managing SSL connections to a server.
 */

#ifndef LINK_H_
#define LINK_H_

#include "us_extern.h"

#include <QDateTime>
#include <QSslSocket>

/**
 * @class Link
 * @brief A class to manage SSL connections to a server.
 *
 * This class handles connecting to, disconnecting from, and communicating with a server
 * using SSL.
 */
class US_UTIL_EXTERN Link : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief Constructs a Link object.
     *
     * @param certPath The path to the SSL certificate.
     */
    Link(QString certPath);

    //! Trust material of a verified session: the instrument's CA, the client certificate and key,
    //! and the name the instrument's certificate must carry.
    struct Trust
    {
        QString caFile;
        QString certFile;
        QString keyFile;
        QString peerName;
    };

    //! A link that verifies the peer against \p trust; the desktop constructor does not verify.
    explicit Link(const Trust& trust);

    //! Connects and completes a verified handshake within \p msecs; false with \p reason.
    bool connectVerified(const QString& host, int port, int msecs, QString& reason);

    //! True while an encrypted session is open (verified when constructed with Trust).
    bool isVerifiedSession() const;

    //! What a command write established.
    enum WriteStatus
    {
        NotSent   = 0, //!< Nothing can have reached the peer
        Delivered = 1, //!< All bytes written to the session and flushed
        Uncertain = 2  //!< The write started but its delivery cannot be established
    };

    //! Writes one command line once; never retried.
    WriteStatus writeCommand(const QByteArray& line, int msecs, QString& note);

    QString   trustError;    ///< Why the trust material could not be loaded; empty when it was
    QString   lastSslErrors; ///< TLS errors of the last handshake
    QDateTime lastStatusAt;  ///< UTC time of the last complete status message

    /**
     * @brief Connects to a server.
     *
     * @param serverAddress The address of the server to connect to.
     * @param port The port to connect to.
     * @return True if the connection was successful, false otherwise.
     */
    bool connectToServer(const QString& serverAddress, const int port);
    bool connectToServer_init_check(const QString& serverAddress, const int port);

    /**
     * @brief Disconnects from the server.
     */
    void disconnectFromServer(void);

    /**
     * @brief Stops the Optima process.
     */
    void stopOptima(void);

    /**
     * @brief Skips the current stage of the Optima process.
     */
    void skipOptimaStage(void);

    QString certPath; ///< Path to the SSL certificate.
    bool disconnected_itself; ///< Indicates if the disconnection was initiated by the client.
    bool connected_itself; ///< Indicates if the connection was initiated by the client.

    QString elapsedTime; ///< Elapsed time.
    QString temperature; ///< Current temperature.
    QString rpm; ///< Current RPM.
    QString omega2T; ///< Omega squared T.
    QString vacuum; ///< Current vacuum level.
    QString current_stage; ///< Current stage.
    QString tot_stages; ///< Total number of stages.
    QString tot_scans; ///< Total number of scans.
    QString running_scans; ///< Number of running scans.

private:
    QSslSocket server; ///< SSL socket for server communication.

    bool       trusted{ false }; ///< Constructed with Trust
    QByteArray rxBuffer;         ///< Received bytes not yet forming a complete message

    void parseStatus(const QByteArray& message);

    Q_SIGNALS:
            /**
             * @brief Signal emitted when disconnected from the server.
             */
            void disconnected(void);

            //! A complete status message was parsed.
            void statusReceived(void);

private slots:
            /**
             * @brief Slot called when SSL errors occur.
             *
             * @param errors List of SSL errors.
             */
            void sslErrors(const QList<QSslError> &errors);

    /**
     * @brief Slot called to receive data from the server.
     */
    void rx(void);

    /**
     * @brief Slot called when disconnected from the server.
     */
    void serverDisconnect(void);
};

#endif /* LINK_H_ */
