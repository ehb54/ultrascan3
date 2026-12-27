//! \file program_input_cases.h
// Ways a caller can hand a program its request on stdin.
#ifndef PROGRAM_INPUT_CASES_H
#define PROGRAM_INPUT_CASES_H

#include <gtest/gtest.h>

#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

namespace ProgramInput
{
struct Ran
{
      int         exitCode = -1;
      QJsonObject answer;
};

inline Ran finish( QProcess& p )
{
   EXPECT_TRUE( p.waitForFinished( 60000 ) );
   const QByteArray out = p.readAllStandardOutput();
   EXPECT_EQ( out.count( '\n' ), 1 ) << out.toStdString();
   return { p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1, QJsonDocument::fromJson( out ).object() };
}

//! Writes the request in one piece.
inline Ran whole( const QString& exe, const QStringList& args, const QByteArray& request )
{
   QProcess p;
   p.start( exe, args );
   EXPECT_TRUE( p.waitForStarted() );
   p.write( request );
   p.closeWriteChannel();
   return finish( p );
}

//! Writes the request in two pieces, the second after the program has had time to read the first.
inline Ran inParts( const QString& exe, const QStringList& args, const QByteArray& request )
{
   QProcess p;
   p.start( exe, args );
   EXPECT_TRUE( p.waitForStarted() );
   p.write( request.left( request.size() / 2 ) );
   EXPECT_TRUE( p.waitForBytesWritten() );
   EXPECT_FALSE( p.waitForFinished( 3000 ) ) << "the program did not wait for the rest of its request";
   p.write( request.mid( request.size() / 2 ) );
   p.closeWriteChannel();
   return finish( p );
}

//! Gives the program a directory as its stdin, which opens but cannot be read.
inline Ran unreadable( const QString& exe, const QStringList& args, const QString& directory )
{
   QProcess p;
   p.setStandardInputFile( directory );
   p.start( exe, args );
   return finish( p );
}
} // namespace ProgramInput

#endif
