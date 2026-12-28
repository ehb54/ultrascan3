//! \file oc_feed_writer.h
//! The live feed as files under the instance's feed directory (README "Live feed files").
#ifndef OC_FEED_WRITER_H
#define OC_FEED_WRITER_H

#include "oc_interfaces.h"

namespace US_OptimaConnector
{
   class FeedWriter : public FeedSink
   {
      public:
         explicit FeedWriter( const QString& root );

         bool startEpoch( int autoflowId, const QString& epoch, QString& error ) override;
         bool writeRadius( int autoflowId, const QString& epoch, const QString& runType, const QString& triple,
                           const QVector<double>& radius, QString& error ) override;
         bool appendScans( int autoflowId, const QString& epoch, const QString& runType, const QString& triple,
                           const QList<QJsonObject>& scans, QString& error ) override;
         bool appendSystem( int autoflowId, const QString& epoch, const QList<QJsonObject>& points,
                            QString& error ) override;
         bool writeHead( int autoflowId, const QJsonObject& head, QString& error ) override;

         //! "c/ch/w" as a file name stem "c.ch.w"
         static QString tripleFile( const QString& triple );
         QString        runDir( int autoflowId ) const;
         QString        epochDir( int autoflowId, const QString& epoch ) const;

      private:
         bool appendLines( const QString& path, const QList<QJsonObject>& lines, QString& error );
         bool ensureDir( const QString& path, QString& error );

         QString root;
   };
}

#endif
