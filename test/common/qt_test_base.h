// test/common/qt_test_base.h
#ifndef QT_TEST_BASE_H
#define QT_TEST_BASE_H

#include <QApplication>
#include <QCoreApplication>
#include <QEventLoop>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>
#include <QWidget>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <memory>
#include <ostream>

//! Print a QString as text, not bytes, when a gtest assertion fails.
//! Every gtest source must include this header, directly or through another
//! test base: the linker keeps one PrintToString<QString> for the whole test
//! binary, and a copy compiled without this overload prints bytes.
inline void PrintTo( const QString& text, std::ostream* os )
{
   *os << '"' << text.toStdString() << '"';
}

/**
 * Base class for all Qt-related tests
 */
class QtTestBase : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        if (!QCoreApplication::instance()) {
            static int argc = 1;
            static char* argv[] = {const_cast<char*>("test")};
            app_ = std::make_unique<QCoreApplication>(argc, argv);
        }
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }

    void SetUp() override {}
    void TearDown() override {}

    void processEvents() { QCoreApplication::processEvents(); }

private:
    static std::unique_ptr<QCoreApplication> app_;
};

/**
 * Custom Google Test matchers for Qt types
 */
namespace qt_matchers {

    MATCHER_P(QStringEq, expected, "") {
        return arg == expected;
    }

    MATCHER_P(QStringContains, substring, "") {
        return arg.contains(substring);
    }

    MATCHER(QStringIsEmpty, "") {
        return arg.isEmpty();
    }

    MATCHER_P(SignalEmittedTimes, count, "") {
        return arg.count() == count;
    }

} // namespace qt_matchers

#endif // QT_TEST_BASE_H
