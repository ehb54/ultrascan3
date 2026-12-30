//! \file common_fake_operator_db.h
// A fake database for the operator assignment tests. The labs have no rotors,
// so the queries before a lab read end with NOROWS.
#ifndef COMMON_FAKE_OPERATOR_DB_H
#define COMMON_FAKE_OPERATOR_DB_H

#include "ius_db_provider.h"
#include "mock_us_db2.h"
#include "us_session.h"

#include <QApplication>
#include <QMessageBox>
#include <QTimer>

using ::testing::_;
using ::testing::An;
using ::testing::Invoke;
using ::testing::NiceMock;

namespace
{
//! What the fake database answers: operator rows by instrument ID
struct Fixture
{
      QMap<QString, QList<QStringList>> operators;
      QStringList                       queried;
      bool                              failOperators = false;
      int                               userLevel     = 4;
};

class FakeProvider : public IUS_DBProvider
{
   public:
      explicit FakeProvider( Fixture* f ) : fixture( f )
      {
      }

      std::unique_ptr<IUS_DB2> open() override
      {
         struct Result
         {
               QList<QStringList> rows;
               int                row    = -1;
               int                status = IUS_DB2::OK;
         };
         auto     db     = std::make_unique<NiceMock<US_DB2_Mock>>();
         auto     result = std::make_shared<Result>();
         Fixture* f      = fixture;

         ON_CALL( *db, query( An<const QStringList&>() ) )
            .WillByDefault( Invoke(
               [f, result]( const QStringList& q )
               {
                  const QString name = q[0];
                  f->queried << name;
                  *result = Result();

                  if ( name == "get_user_info" )
                  {
                     result->rows << QStringList{ "8", "Jan", "Doe", "", "", QString::number( f->userLevel ) };
                  }
                  else if ( name == "get_lab_names" )
                  {
                     result->rows << QStringList{ "1" };
                  }
                  else if ( name == "get_lab_info" )
                  {
                     result->rows << QStringList{ "guid", "Lab", "Building", "Room" };
                  }
                  else if ( name == "get_instrument_names" )
                  {
                     result->rows << QStringList{ "5" } << QStringList{ "6" };
                  }
                  else if ( name == "get_instrument_info_new" )
                  {
                     result->rows << QStringList{ "Optima " + q[1] };
                  }
                  else if ( name.startsWith( "get_operator_names" ) )
                  {
                     result->rows = f->operators.value( q[1] );
                  }

                  result->status = result->rows.isEmpty() ? IUS_DB2::NOROWS : IUS_DB2::OK;

                  if ( f->failOperators && name == "get_operator_names_active" )
                  {
                     result->status = IUS_DB2::DBERROR;
                  }
               } ) );
         ON_CALL( *db, next() ).WillByDefault( Invoke( [result] { return ++result->row < result->rows.size(); } ) );
         ON_CALL( *db, value( _ ) )
            .WillByDefault( Invoke(
               [result]( unsigned column )
               {
                  const int row = qMax( result->row, 0 );
                  return row < result->rows.size() ? QVariant( result->rows[row].value( column ) ) : QVariant();
               } ) );
         ON_CALL( *db, lastErrno() ).WillByDefault( Invoke( [result] { return result->status; } ) );

         return db;
      }

   private:
      Fixture* fixture;
};

//! Accept every message box and keep its text
inline void collectWarnings( QTimer& timer, QStringList& warnings )
{
   QObject::connect( &timer,
                     &QTimer::timeout,
                     [&warnings]
                     {
                        for ( QWidget* widget : QApplication::topLevelWidgets() )
                        {
                           auto* message = qobject_cast<QMessageBox*>( widget );
                           if ( message != nullptr && message->isVisible() )
                           {
                              warnings << message->text();
                              message->accept();
                           }
                        }
                     } );
   timer.start( 20 );
}

} // namespace

#endif
