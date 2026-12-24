!include("../Common/retroshare_plugin.pri"): error("Could not include file ../Common/retroshare_plugin.pri")

# Generated files must never be shared between Qt major versions or build modes.
CONFIG(debug, debug|release) {
    RETROCHESS_BUILD_MODE = debug
} else {
    RETROCHESS_BUILD_MODE = release
}
RETROCHESS_GENERATED_DIR = $$OUT_PWD/temp/qt$${QT_MAJOR_VERSION}/$${RETROCHESS_BUILD_MODE}
OBJECTS_DIR = $$RETROCHESS_GENERATED_DIR/obj
MOC_DIR = $$RETROCHESS_GENERATED_DIR/moc
RCC_DIR = $$RETROCHESS_GENERATED_DIR/qrc
UI_DIR = $$RETROCHESS_GENERATED_DIR/ui

############################ RetroChess own version ##############################
# Version numbers are in retrochess_version.h.in; the git commit is read here.
RETROCHESS_GIT_REV = 0000000
exists($$PWD/.git/HEAD) {
	RETROCHESS_GIT_SHA = $$cat($$PWD/.git/HEAD)
	contains(RETROCHESS_GIT_SHA, "ref:"): RETROCHESS_GIT_SHA = $$cat($$PWD/.git/$$last(RETROCHESS_GIT_SHA))
	!isEmpty(RETROCHESS_GIT_SHA): RETROCHESS_GIT_REV = $$str_member($$RETROCHESS_GIT_SHA, 0, 6)
	# re-run qmake on the next "make" after a commit, pull or checkout
	QMAKE_INTERNAL_INCLUDED_FILES += $$PWD/.git/HEAD $$PWD/.git/logs/HEAD
}
QMAKE_SUBSTITUTES += retrochess_version.h.in
INCLUDEPATH += $$OUT_PWD

greaterThan(QT_MAJOR_VERSION, 4) {
	# Qt 5 and Qt 6
	QT += widgets
}

exists($$[QMAKE_MKSPECS]/features/mobility.prf) {
  CONFIG += mobility
} else {
  QT += multimedia
}
CONFIG += qt uic qrc resources
MOBILITY = multimedia
DESTDIR = lib
TARGET = RetroChess

DEPENDPATH  += ../../retroshare-gui/src/temp/ui ../../libretroshare/src
INCLUDEPATH += ../../retroshare-gui/src/temp/ui ../../libretroshare/src
INCLUDEPATH += ../../retroshare-gui/src/retroshare-gui

INCLUDEPATH += ../../rapidjson-1.1.0

#################################### Linux ########################################

linux-* {
	#INCLUDEPATH += /usr/include
}

#################################### Windows #####################################

win32 {
	LIBS_DIR = $$PWD/../../../libs
	# Use the toolchain's CRT, matching RetroShare. Tunnel buffers are
	# allocated by the core and freed by this plugin; never force -lucrt
	# into an MSVCRT build.
}

	QMAKE_CXXFLAGS *= -Wall

# RapidJSON 1.1.0 contains an assignment operator that modifies const members.
# GCC 15 checks this eagerly in template bodies, even when it is never used.
greaterThan(QMAKE_GCC_MAJOR_VERSION, 14) {
	QMAKE_CXXFLAGS += -Wno-template-body
}

################################### HEADERS & SOURCES #############################

SOURCES = RetroChessPlugin.cpp               \
          4connect/FourConnect.cpp           \
          backgammon/RetroChessBackgammon.cpp \
          backgammon/core/BgRules.cpp \
          backgammon/core/BgMatch.cpp \
          backgammon/services/BackgammonService.cpp \
          backgammon/gui/BackgammonGameWindow.cpp \
          backgammon/gui/BackgammonSettingsWidget.cpp \
          backgammon/gui/BackgammonSettingsDialog.cpp \
          backgammon/gui/BackgammonResultDialog.cpp \
          backgammon/gui/BackgammonSounds.cpp \
          backgammon/gui/BoardTheme.cpp \
          backgammon/gui/BoardWidget.cpp \
          backgammon/gui/BackgammonSettings.cpp \
          backgammon/gui/toaster/BackgammonToaster.cpp \
          backgammon/gui/toaster/BackgammonToasterNotify.cpp \
          services/p3RetroChess.cc           \
          services/rsRetroChessItems.cc \
          gui/NEMainpage.cpp \
          gui/RetroChessNotify.cpp \
          gui/chess.cpp \
          gui/ChessDebugWidget.cpp \
          gui/RetroChessDebugDialog.cpp \
          gui/ChessSpectatorsWidget.cpp \
          gui/ChessBoard.cpp \
          gui/ChessPosition.cpp \
          gui/RetroChessSessionService.cpp \
          gui/RetroChessLeaderboard.cpp \
          gui/ChessGameHistory.cpp \
          gui/ChessGameReviewDialog.cpp \
          gui/tile.cpp \
          gui/RetroChessChatWidgetHolder.cpp \
          gui/RetroChessSettings.cpp \
          gui/RetroChessUserNotify.cpp \
          gui/toaster/ChessToaster.cpp \
          gui/toaster/RetroChessToasterNotify.cpp \
          gui/ChessClockWidget.cpp \
          gui/ChessGameSetupDialog.cpp

HEADERS = RetroChessPlugin.h                 \
          4connect/FourBoard.h               \
          4connect/FourConnect.h             \
          backgammon/RetroChessBackgammon.h \
          backgammon/core/BgRules.h \
          backgammon/core/BgMatch.h \
          backgammon/services/BackgammonService.h \
          backgammon/services/BackgammonDebug.h \
          backgammon/gui/BackgammonConstants.h \
          backgammon/gui/BackgammonGameWindow.h \
          backgammon/gui/BackgammonSettingsWidget.h \
          backgammon/gui/BackgammonSettingsDialog.h \
          backgammon/gui/BackgammonResultDialog.h \
          backgammon/gui/BackgammonSounds.h \
          backgammon/gui/BackgammonStyle.h \
          backgammon/gui/BoardTheme.h \
          backgammon/gui/BoardWidget.h \
          backgammon/gui/BackgammonSettings.h \
          backgammon/gui/toaster/BackgammonToaster.h \
          backgammon/gui/toaster/BackgammonToasterNotify.h \
          gui/ChessDebugWidget.h \
          gui/RetroChessDebugDialog.h \
          gui/ChessSpectatorsWidget.h \
          gui/ChessBoard.h \
          gui/ChessPosition.h \
          gui/RetroChessSessionService.h \
          gui/RetroChessLeaderboard.h \
          gui/ChessGameHistory.h \
          gui/ChessGameReviewDialog.h \
          services/p3RetroChess.h            \
          services/RetroChessTunnelDebug.h   \
          services/rsRetroChessItems.h       \
          interface/rsRetroChess.h \
          gui/NEMainpage.h \
          gui/RetroChessNotify.h \
          gui/tile.h \
          gui/chess.h \
          gui/RetroChessChatWidgetHolder.h \
          gui/RetroChessSettings.h \
          gui/RetroChessUserNotify.h \
          gui/toaster/ChessToaster.h \
          gui/toaster/RetroChessToasterNotify.h \
          gui/ChessTimeControl.h \
          gui/ChessClockWidget.h \
          gui/ChessGameSetupDialog.h

FORMS += \
          gui/NEMainpage.ui \
          gui/RetroChessDebugDialog.ui \
          gui/chess.ui \
          gui/toaster/ChessToaster.ui \
          4connect/FourResultDialog.ui \
          backgammon/gui/BackgammonGameWindow.ui \
          backgammon/gui/BackgammonSettingsWidget.ui \
          backgammon/gui/BackgammonSettingsDialog.ui \
          backgammon/gui/BackgammonResultDialog.ui \
          backgammon/gui/toaster/BackgammonToaster.ui

RESOURCES = gui/RetroChess_images.qrc
RESOURCES += gui/RetroChess_pieces.qrc
RESOURCES += backgammon/gui/Backgammon_images.qrc
RESOURCES += backgammon/gui/Backgammon_sounds.qrc
RESOURCES += backgammon/gui/Backgammon_qss.qrc
RESOURCES += lang/RetroChess_lang.qrc

# Translations: "lupdate RetroChess.pro" updates the .ts files from the
# sources, "lrelease RetroChess.pro" compiles them into the .qm files that
# lang/RetroChess_lang.qrc builds into the plugin (as in FeedReader).
TRANSLATIONS += \
			lang/RetroChess_af.ts \
			lang/RetroChess_ar.ts \
			lang/RetroChess_be.ts \
			lang/RetroChess_bg.ts \
			lang/RetroChess_bs.ts \
			lang/RetroChess_ca_ES.ts \
			lang/RetroChess_cs.ts \
			lang/RetroChess_da.ts \
			lang/RetroChess_de.ts \
			lang/RetroChess_el.ts \
			lang/RetroChess_en.ts \
			lang/RetroChess_es.ts \
			lang/RetroChess_et.ts \
			lang/RetroChess_fi.ts \
			lang/RetroChess_fr.ts \
			lang/RetroChess_ga.ts \
			lang/RetroChess_hr.ts \
			lang/RetroChess_hu.ts \
			lang/RetroChess_is.ts \
			lang/RetroChess_it.ts \
			lang/RetroChess_ja_JP.ts \
			lang/RetroChess_ko.ts \
			lang/RetroChess_lb.ts \
			lang/RetroChess_lt.ts \
			lang/RetroChess_lv.ts \
			lang/RetroChess_mk.ts \
			lang/RetroChess_mt.ts \
			lang/RetroChess_nb.ts \
			lang/RetroChess_nl.ts \
			lang/RetroChess_pl.ts \
			lang/RetroChess_pt.ts \
			lang/RetroChess_ro.ts \
			lang/RetroChess_ru.ts \
			lang/RetroChess_sk.ts \
			lang/RetroChess_sl.ts \
			lang/RetroChess_sq.ts \
			lang/RetroChess_sr.ts \
			lang/RetroChess_sv.ts \
			lang/RetroChess_tr.ts \
			lang/RetroChess_uk.ts \
			lang/RetroChess_zh_CN.ts \
			lang/RetroChess_zh_TW.ts

# Backgammon (backgammon/) includes "core/...", "gui/..." and "services/..."
# relative to its own folder, as in the standalone plugin, and needs C++17.
INCLUDEPATH += $$PWD/backgammon
DEPENDPATH  += $$PWD/backgammon
CONFIG += c++17
