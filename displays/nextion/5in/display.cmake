target_sources(app PRIVATE
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/Ui/Display.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/Ui/DisplayWidgets.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Display/DisplayFormat.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Display/DisplayText.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/Ui/DisplayView.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/Ui/DisplayPanel.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/Ui/DisplayPins.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/Ui/DisplayNetwork.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/Ui/DisplayPicker.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/Ui/DisplayImage.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Display/DisplayImageStore.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Display/ModeCells.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Display/MdiConsole.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/Ui/DisplayMdi.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/NextionLink.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/NextionFrame.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/NextionAttrs.cpp
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/NextionUpload.cpp
)

target_include_directories(app PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${SCREWSYNC_MAIN_DIR}/lib/Display
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion
    ${SCREWSYNC_MAIN_DIR}/lib/Nextion/Ui
)
