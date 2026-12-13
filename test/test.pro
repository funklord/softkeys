# softkeys' own tests. Built by `make test` only, never by `make`.

TEMPLATE = app
TARGET = softkeys-tests
QT += testlib widgets
CONFIG += console
CONFIG -= app_bundle

include(../softkeys.pri)

QMAKE_CXXFLAGS += -Wall -Wextra

# At -Os, as softkeys.pro builds what ships: a suite compiled at qmake's
# default -O2 has never run the code a consumer gets.
CONFIG += release
QMAKE_CXXFLAGS_RELEASE -= -O2
QMAKE_CXXFLAGS_RELEASE += -Os

SOURCES += main.cpp
