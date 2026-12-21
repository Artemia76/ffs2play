find_package(Qt6 REQUIRED COMPONENTS Test)

qt_add_executable(tst_core
    tst_core.cpp
    ${PROJECT_SOURCE_DIR}/tools/atcname.cpp ${PROJECT_SOURCE_DIR}/tools/atcname.h
    ${PROJECT_SOURCE_DIR}/tools/clogger.cpp ${PROJECT_SOURCE_DIR}/tools/clogger.h
    ${PROJECT_SOURCE_DIR}/tools/crypto.cpp ${PROJECT_SOURCE_DIR}/tools/crypto.h
    ${PROJECT_SOURCE_DIR}/tools/datagram.cpp ${PROJECT_SOURCE_DIR}/tools/datagram.h
    ${PROJECT_SOURCE_DIR}/tools/fgpropertylist.cpp ${PROJECT_SOURCE_DIR}/tools/fgpropertylist.h
    ${PROJECT_SOURCE_DIR}/tools/calculation.cpp ${PROJECT_SOURCE_DIR}/tools/calculation.h
    ${PROJECT_SOURCE_DIR}/tools/datetime.cpp ${PROJECT_SOURCE_DIR}/tools/datetime.h
    ${PROJECT_SOURCE_DIR}/sim/aircraftstate.cpp ${PROJECT_SOURCE_DIR}/sim/aircraftstate.h
    ${PROJECT_SOURCE_DIR}/sim/fgdatagram.cpp ${PROJECT_SOURCE_DIR}/sim/fgdatagram.h
    ${PROJECT_SOURCE_DIR}/net/trajectory.cpp ${PROJECT_SOURCE_DIR}/net/trajectory.h
    ${PROJECT_SOURCE_DIR}/net/peerport.cpp ${PROJECT_SOURCE_DIR}/net/peerport.h
    ${PROJECT_SOURCE_DIR}/net/upnpclient.cpp ${PROJECT_SOURCE_DIR}/net/upnpclient.h
    ${PROJECT_SOURCE_DIR}/web/caddrrequest.cpp ${PROJECT_SOURCE_DIR}/web/caddrrequest.h
    ${PROJECT_SOURCE_DIR}/web/updateinfo.cpp ${PROJECT_SOURCE_DIR}/web/updateinfo.h
    ${PROJECT_SOURCE_DIR}/disk/pluginpackage.cpp ${PROJECT_SOURCE_DIR}/disk/pluginpackage.h
)

target_include_directories(tst_core PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(tst_core PRIVATE
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Xml Qt6::Protobuf Qt6::Test ${FFS2PLAY_QT_ZIP}
    ffs2play_proto
    OpenSSL::Crypto)
if(WIN32)
    target_link_libraries(tst_core PRIVATE ws2_32 crypt32 advapi32 user32)
endif()

add_test(NAME tst_core COMMAND tst_core)
if(WIN32)
    # Find Qt and OpenSSL DLLs when running from the build tree
    get_filename_component(_ossl_root "${OPENSSL_INCLUDE_DIR}" DIRECTORY)
    set_tests_properties(tst_core PROPERTIES
        ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:${QT6_INSTALL_PREFIX}/bin;PATH=path_list_prepend:${_ossl_root}/bin")
endif()
