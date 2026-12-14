//! \file us_gmp_assignment.h
//! The rules for changing who signs a GMP report, shared by the desktop
//! e-signer and us_gmp_sign.
#ifndef US_GMP_ASSIGNMENT_H
#define US_GMP_ASSIGNMENT_H

#include <QList>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

//! One role (operators, reviewers or approvers) after a change.
struct US_GmpRoleMerge
{
   QStringList names;            //!< the role's list: signed parties first, then the rest
   QStringList toSign;           //!< the parties still to sign, in order
   bool        complete = false; //!< the role had parties and all had signed: it cannot change
};

//! A person is identified by the number before the first "." of a label
//! ("12. Last, First"), as signing does.
class US_GmpAssignment
{
   public:
      //! "12. Last, First"
      static QString label( int personID, const QString& lastName, const QString& firstName );

      //! Merges one role.  \a stored is the role's list, \a signedIDs everyone
      //! who has signed, and \a requested the role's new parties, or nothing to
      //! keep the role as it is.
      //!  - Parties who signed stay, with their stored labels.
      //!  - A complete role ignores \a requested.
      //!  - \a requested replaces the parties who have not signed; anyone in it
      //!    who signed in this role already is left out, and a person is
      //!    listed once.  Someone who signed in another role is added, for
      //!    multipleRoles() to find.
      static US_GmpRoleMerge mergeRole( const QStringList& stored, const QSet< int >& signedIDs,
                                        const std::optional< QStringList >& requested );

      //! Who signs, in order: the operators', reviewers' and approvers' parties
      //! still to sign, each person once.
      static QStringList toSign( const QList< US_GmpRoleMerge >& roles );

      //! The people listed in more than one of \a roles, by ID, ascending.
      static QList< int > multipleRoles( const QList< QStringList >& roles );

      //! Whether \a a and \a b list the same people, in any order.
      static bool sameParties( const QStringList& a, const QStringList& b );

      //! The admin log comment for a change from \a before to \a after, each
      //! holding the operators', reviewers' and approvers' lists: per role
      //! "NONE" when its people are the same, otherwise "(old) to (new)".
      static QString changeComment( const QList< QStringList >& before, const QList< QStringList >& after );

      //! \a logJson (createUpdateLogJson) with an "Updated by (N)" entry
      //! appended, N counting the earlier ones.  The entry holds "Person",
      //! "timeDate" and "Comment", plus \a extra's members.  An empty log
      //! starts a new one; anything else that is not an object returns false.
      static bool withUpdate( const QString& logJson, const QString& person, const QString& timeDate,
                              const QString& comment, const QList< QPair< QString, QString > >& extra, QString& out );
};

#endif
