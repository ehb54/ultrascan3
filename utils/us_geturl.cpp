//! \file us_geturl.cpp
#include "us_geturl.h"

US_GetUrl::US_GetUrl() {
   // Owned by this object, so it is freed with it
   manager = new QNetworkAccessManager( this );
}

void US_GetUrl::get( const QString & url) {
   m_DownloadedData.clear();

   connect(manager, &QNetworkAccessManager::finished,
           this, &US_GetUrl::ReplyFinished, Qt::UniqueConnection);

   manager->get(QNetworkRequest(QUrl(url)));
}

void US_GetUrl::ReplyFinished(QNetworkReply *reply) {
   // Only a successful reply is data; after an error (HTTP error status,
   // refused or dropped connection) the downloaded data is empty
   m_DownloadedData = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
   // The manager does not free finished replies
   reply->deleteLater();
   emit downloaded();
}

QByteArray US_GetUrl::downloadedData() const {
   return m_DownloadedData;
}
