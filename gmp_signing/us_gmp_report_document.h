//! \file us_gmp_report_document.h
//! A GMP report's sections, captured once at generation, and the layouts that
//! assemble them into the report's HTML.  No widgets and no database.
#ifndef US_GMP_REPORT_DOCUMENT_H
#define US_GMP_REPORT_DOCUMENT_H

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

//! One section of the report's HTML, as the reporter wrote it.
struct US_GmpReportSection
{
   QString id;       //!< stable section ID, such as "triple_model_integration"
   QString instance; //!< which one, such as "2/A/260|2DSA-IT"; empty when there is one
   QString html;

   bool operator==( const US_GmpReportSection& o ) const
   {
      return id == o.id && instance == o.instance && html == o.html;
   }
};

//! Section markers: HTML comments the reporter writes where a section starts.
class US_GmpReportMarkers
{
   public:
      //! The marker that starts section \a id.
      static QString start( const QString& id, const QString& instance = QString() );
      //! The HTML without markers: what the report prints.
      static QString strip( const QString& html );
      //! The sections of marked HTML, in order.  Text before the first marker
      //! belongs to a "document_head" section.
      static QList< US_GmpReportSection > split( const QString& html );
};

//! What the report is rendered from: its sections, the images they show, its
//! results and who and what produced it.  Stored as a directory: bundle.json
//! and assets/.
struct US_GmpReportBundle
{
   static const int     formatVersion = 1;
   //! Where the images' directory stands in the stored HTML.
   static const QString assetToken;

   QList< US_GmpReportSection > sections;
   QStringList                  assets;   //!< image file names under assets/
   QByteArray                   results;  //!< the results JSON, as stored with the report
   QJsonObject                  metadata; //!< run, reporter build, layout pinned at generation

   //! The bundle of marked HTML whose images are in \a runDir.  Image paths
   //! under \a runDir become assetToken paths; those files are listed.
   static US_GmpReportBundle capture( const QString& markedHtml, const QString& runDir, const QByteArray& results,
                                      const QJsonObject& metadata );
   //! Writes bundle.json and copies the listed assets from \a runDir.
   bool write( const QString& dir, const QString& runDir, QString& error ) const;
   //! Reads a bundle written by write(); refuses another format version.
   static bool read( const QString& dir, US_GmpReportBundle& bundle, QString& error );
   //! SHA-256 of bundle.json and every asset, lowercase hex.
   static QByteArray digest( const QString& dir, QString& error );
   //! The bundle directory as the tar archive stored for the LIMS (tar -cf archive -C dir .).
   static bool pack( const QString& dir, QByteArray& archive, QString& error );
   //! Every section ID in the bundle, first appearance order.
   QStringList sectionIds() const;
};

//! How sections are placed.  Standard is the order the reporter wrote them.
struct US_GmpReportLayout
{
   struct Item
   {
      QString type;      //!< section, remaining_sections, heading, text, image, page_break, interpretation
      QString id;        //!< section ID, or the interpretation's field ID
      QString text;      //!< heading or text, or the interpretation's label
      QString asset;     //!< image file under the template's assets
      QString caption;   //!< image caption
      bool    required = false;
   };

   QString       name;
   QString       version;
   QList< Item > items; //!< empty for the standard layout

   bool                      isStandard() const { return items.isEmpty(); }
   static US_GmpReportLayout standard();
   //! Parses a layout's JSON; false with \a error for anything not understood.
   static bool               parse( const QByteArray& json, US_GmpReportLayout& layout, QString& error );
};

//! Assembles a bundle into the report's HTML by a layout.
class US_GmpReportBuilder
{
   public:
      //! The HTML, with image paths under \a assetsDir and template images
      //! under \a templateAssetsDir.  \a fields holds the interpretation text
      //! by field ID.  Refuses a layout that leaves out a section the bundle
      //! has, names a required section it lacks, or misses a required field.
      static bool html( const US_GmpReportBundle& bundle, const US_GmpReportLayout& layout,
                        const QMap< QString, QString >& fields, const QString& assetsDir, const QString& templateAssetsDir,
                        QString& html, QString& error );
};

#endif
