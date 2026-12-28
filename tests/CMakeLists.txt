find_package(Qt6 REQUIRED COMPONENTS Test)

qt_add_executable(tst_core
    tst_core.cpp
    ${PROJECT_SOURCE_DIR}/tools/atcname.cpp ${PROJECT_SOURCE_DIR}/tools/atcname.h
    ${PROJECT_SOURCE_DIR}/tools/clogger.cpp ${PROJECT_SOURCE_DIR}/tools/clogger.h
    ${PROJECT_SOURCE_DIR}/tools/crypto.cpp ${PROJECT_SOURCE_DIR}/tools/crypto.h
    ${PROJECT_SOURCE_DIR}/tools/datagram.cpp ${PROJECT_SOURCE_DIR}/tools/datagram.h
    ${PROJECT_SOURCE_DIR}/tools/fgpropertylist.cpp ${PROJECT_SOURCE_DIR}/tools/fgpropertylist.h
    ${PROJECT_SOURCE_DIR}/tools/simple_file_parser.cpp ${PROJECT_SOURCE_DIR}/tools/simple_file_parser.h
    ${PROJECT_SOURCE_DIR}/tools/calculation.cpp ${PROJECT_SOURCE_DIR}/tools/calculation.h
    ${PROJECT_SOURCE_DIR}/tools/datetime.cpp ${PROJECT_SOURCE_DIR}/tools/datetime.h
    ${PROJECT_SOURCE_DIR}/sim/aircraftstate.cpp ${PROJECT_SOURCE_DIR}/sim/aircraftstate.h
    ${PROJECT_SOURCE_DIR}/sim/cameraview.cpp ${PROJECT_SOURCE_DIR}/sim/cameraview.h
    ${PROJECT_SOURCE_DIR}/sim/fgdatagram.cpp ${PROJECT_SOURCE_DIR}/sim/fgdatagram.h
    ${PROJECT_SOURCE_DIR}/net/trajectory.cpp ${PROJECT_SOURCE_DIR}/net/trajectory.h
    ${PROJECT_SOURCE_DIR}/net/peerport.cpp ${PROJECT_SOURCE_DIR}/net/peerport.h
    ${PROJECT_SOURCE_DIR}/net/stunclient.cpp ${PROJECT_SOURCE_DIR}/net/stunclient.h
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
target_compile_definitions(tst_core PRIVATE TRANSLATIONS_DIR="${PROJECT_BINARY_DIR}")
add_dependencies(tst_core ffs2play_lrelease)
if(WIN32)
    target_link_libraries(tst_core PRIVATE ws2_32 crypt32 advapi32 user32)
endif()

# Peers of the P2P manager, without SimConnect
qt_add_executable(tst_p2p
    tst_p2p.cpp
    ${PROJECT_SOURCE_DIR}/net/peer.cpp ${PROJECT_SOURCE_DIR}/net/peer.Requests.cpp
    ${PROJECT_SOURCE_DIR}/net/peer.Event.cpp ${PROJECT_SOURCE_DIR}/net/peer.h
    ${PROJECT_SOURCE_DIR}/disk/aibaseparser.cpp ${PROJECT_SOURCE_DIR}/disk/aibaseparser.h
    ${PROJECT_SOURCE_DIR}/disk/aimapping.cpp ${PROJECT_SOURCE_DIR}/disk/aimapping.h
    ${PROJECT_SOURCE_DIR}/disk/fgaiparser.cpp ${PROJECT_SOURCE_DIR}/disk/fgaiparser.h
    ${PROJECT_SOURCE_DIR}/disk/icaotypes.cpp ${PROJECT_SOURCE_DIR}/disk/icaotypes.h
    ${PROJECT_SOURCE_DIR}/ressources.qrc
    ${PROJECT_SOURCE_DIR}/disk/xpaiparser.cpp ${PROJECT_SOURCE_DIR}/disk/xpaiparser.h
    ${PROJECT_SOURCE_DIR}/disk/xpcslparser.cpp ${PROJECT_SOURCE_DIR}/disk/xpcslparser.h
    ${PROJECT_SOURCE_DIR}/net/p2pmanager.cpp ${PROJECT_SOURCE_DIR}/net/p2pmanager.h
    ${PROJECT_SOURCE_DIR}/net/tcpclient.cpp ${PROJECT_SOURCE_DIR}/net/tcpclient.h
    ${PROJECT_SOURCE_DIR}/net/tcpserver.cpp ${PROJECT_SOURCE_DIR}/net/tcpserver.h
    ${PROJECT_SOURCE_DIR}/net/udpserver.cpp ${PROJECT_SOURCE_DIR}/net/udpserver.h
    ${PROJECT_SOURCE_DIR}/net/trajectory.cpp ${PROJECT_SOURCE_DIR}/net/trajectory.h
    ${PROJECT_SOURCE_DIR}/net/peerport.cpp ${PROJECT_SOURCE_DIR}/net/peerport.h
    ${PROJECT_SOURCE_DIR}/net/stunclient.cpp ${PROJECT_SOURCE_DIR}/net/stunclient.h
    ${PROJECT_SOURCE_DIR}/net/upnpclient.cpp ${PROJECT_SOURCE_DIR}/net/upnpclient.h
    ${PROJECT_SOURCE_DIR}/sim/aircraftstate.cpp ${PROJECT_SOURCE_DIR}/sim/aircraftstate.h
    ${PROJECT_SOURCE_DIR}/sim/analyzer.cpp ${PROJECT_SOURCE_DIR}/sim/analyzer.h
    ${PROJECT_SOURCE_DIR}/sim/fgdatagram.cpp ${PROJECT_SOURCE_DIR}/sim/fgdatagram.h
    ${PROJECT_SOURCE_DIR}/sim/fgmanager.cpp ${PROJECT_SOURCE_DIR}/sim/fgmanager.h
    ${PROJECT_SOURCE_DIR}/sim/simbasemanager.cpp ${PROJECT_SOURCE_DIR}/sim/simbasemanager.h
    ${PROJECT_SOURCE_DIR}/sim/simconnector.cpp ${PROJECT_SOURCE_DIR}/sim/simconnector.h
    ${PROJECT_SOURCE_DIR}/sim/xpmanager.cpp ${PROJECT_SOURCE_DIR}/sim/xpmanager.h
    ${PROJECT_SOURCE_DIR}/tools/atcname.cpp ${PROJECT_SOURCE_DIR}/tools/atcname.h
    ${PROJECT_SOURCE_DIR}/tools/calculation.cpp ${PROJECT_SOURCE_DIR}/tools/calculation.h
    ${PROJECT_SOURCE_DIR}/tools/clogger.cpp ${PROJECT_SOURCE_DIR}/tools/clogger.h
    ${PROJECT_SOURCE_DIR}/tools/datagram.cpp ${PROJECT_SOURCE_DIR}/tools/datagram.h
    ${PROJECT_SOURCE_DIR}/tools/datetime.cpp ${PROJECT_SOURCE_DIR}/tools/datetime.h
    ${PROJECT_SOURCE_DIR}/tools/fgpropertylist.cpp ${PROJECT_SOURCE_DIR}/tools/fgpropertylist.h
    ${PROJECT_SOURCE_DIR}/tools/iniparser.cpp ${PROJECT_SOURCE_DIR}/tools/iniparser.h
    ${PROJECT_SOURCE_DIR}/tools/simple_file_parser.cpp ${PROJECT_SOURCE_DIR}/tools/simple_file_parser.h
)
target_include_directories(tst_p2p PRIVATE ${PROJECT_SOURCE_DIR})
target_compile_definitions(tst_p2p PRIVATE $<$<CONFIG:Debug>:FFS_DEBUG=1>)
target_link_libraries(tst_p2p PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Sql Qt6::Xml Qt6::Protobuf Qt6::Test
    ffs2play_proto)
if(WIN32)
    target_compile_definitions(tst_p2p PRIVATE _WINSOCKAPI_ NOMINMAX)
    target_link_libraries(tst_p2p PRIVATE shlwapi shell32 ws2_32 iphlpapi user32 ole32)
endif()

add_test(NAME tst_core COMMAND tst_core)
add_test(NAME tst_p2p COMMAND tst_p2p)
if(WIN32)
    # Find Qt and OpenSSL DLLs when running from the build tree
    get_filename_component(_ossl_root "${OPENSSL_INCLUDE_DIR}" DIRECTORY)
    set_tests_properties(tst_core tst_p2p PROPERTIES
        ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:${QT6_INSTALL_PREFIX}/bin;PATH=path_list_prepend:${_ossl_root}/bin")
endif()
