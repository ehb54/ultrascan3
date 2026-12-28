//! \file us_program_input.h
#ifndef US_PROGRAM_INPUT_H
#define US_PROGRAM_INPUT_H

#include <QByteArray>

#include <cstdio>

//! How reading a program's input ended.
enum class US_ProgramInputStatus
{
   Complete,  //!< All of the input was read
   TooLong,   //!< There is more than the limit
   Unreadable //!< The input could not be read
};

/*! \brief Read all of a program's input, to its end.

    A pipe delivers what has been written so far, so one read may return only
    the first part of a request.
    \param stream   The input, normally stdin
    \param maxBytes The longest input accepted
    \param input    Set to the input; empty unless it is complete
*/
inline US_ProgramInputStatus us_read_program_input( std::FILE* stream, int maxBytes, QByteArray& input )
{
   input.resize( maxBytes + 1 );
   // Returns less than asked for only at the end of the input or on an error
   const std::size_t           size   = std::fread( input.data(), 1, static_cast<std::size_t>( input.size() ), stream );
   const US_ProgramInputStatus status = std::ferror( stream ) != 0                    ? US_ProgramInputStatus::Unreadable
                                        : size > static_cast<std::size_t>( maxBytes ) ? US_ProgramInputStatus::TooLong
                                                                                      : US_ProgramInputStatus::Complete;
   input.resize( status == US_ProgramInputStatus::Complete ? static_cast<int>( size ) : 0 );
   return status;
}

#endif
