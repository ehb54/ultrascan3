//! \file us_termination.h
#ifndef US_TERMINATION_H
#define US_TERMINATION_H

#include "us_extern.h"

//! \brief Makes a termination request close the program's windows, as if the
//! person had closed them, so each window can ask to save first.
//!
//! The launcher asks the programs it started to close with
//! QProcess::terminate(). On Windows that already closes their windows; on
//! macOS and Linux it sends SIGTERM, which would otherwise end the program at
//! once. A window that refuses to close, such as one whose save was cancelled,
//! keeps the program running. A program with no window showing, such as a
//! headless run, still ends at once.
class US_GUI_EXTERN US_Termination
{
   public:
      //! \brief Install the SIGTERM handling once per process. Needs a
      //! QApplication; does nothing without one, in a headless run, on
      //! Windows, or if done.
      static void install();

      //! \brief Whether install() is in effect in this process.
      static bool installed();
};

#endif
