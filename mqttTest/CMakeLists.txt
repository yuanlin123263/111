cmake_minimum_required(VERSION 3.16)

project(mqttTest VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Quick QuickControls2 Charts)
find_package(Qt6 REQUIRED COMPONENTS Mqtt)

qt_standard_project_setup(REQUIRES 6.5)
include_directories(Comm protocol)

# ============================================================================
# 业务逻辑静态库（Comm/）
#
# 之所以拆成独立的库：逻辑层验证程序（tests/logic_check.cpp）需要链接同一份
# 实现。原先所有源码都塞在 qt_add_qml_module 的 SOURCES 里，产物是 autogen
# 目录下的临时 obj，测试只能手动 g++ 去拼命令行，没法接进 ctest。
# 拆出来后主程序和测试链接的是同一个目标，不会出现"测的和跑的不是同一份代码"。
# ============================================================================
add_library(mqttcore STATIC
    Comm/appmannager.h   Comm/appmannager.cpp
    Comm/mqttconnection.h Comm/mqttconnection.cpp
    Comm/devicemodel.h   Comm/devicemodel.cpp
    Comm/Message.h       Comm/Code.h  Comm/Code.cpp
    Comm/MqttWorker.h    Comm/MqttWorker.cpp
)

target_link_libraries(mqttcore
    PUBLIC Qt6::Core Qt6::Qml Qt6::Network Qt6::Mqtt
)

# DeviceModel / AppMannager 带 QML_ELEMENT / QML_SINGLETON，需要 moc 处理
set_target_properties(mqttcore PROPERTIES
    AUTOMOC ON
    AUTORCC ON
)

qt_add_executable(appmqttTest
    main.cpp
)

qt_add_qml_module(appmqttTest
    URI mqttTest
    VERSION 1.0
    QML_FILES
        Main.qml
        view/MonitorPage.qml
        view/TrendPage.qml
        view/AlarmPage.qml
        view/SettingsPage.qml
)

# Qt for iOS sets MACOSX_BUNDLE_GUI_IDENTIFIER automatically since Qt 6.1.
# If you are developing for iOS or macOS you should consider setting an
# explicit, fixed bundle identifier manually though.
set_target_properties(appmqttTest PROPERTIES
#    MACOSX_BUNDLE_GUI_IDENTIFIER com.example.appmqttTest
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

target_link_libraries(appmqttTest
    PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Charts mqttcore
)

# QML_ELEMENT / QML_SINGLETON 的类型注册需要知道库里有这些类型。
# qt_add_qml_module 只扫描自己 SOURCES 里的头文件，所以要把 mqttcore
# 作为"外部 QML 类型来源"显式声明给它，会生成 mqttcore_appmqttTest.h。
#
# 必须在 qt_add_qml_module 之后调用。
qt6_generate_foreign_qml_types(mqttcore appmqttTest)

# 上面生成的 mqttcore_appmqttTest.h 落在构建目录根部，而
# qmltyperegistrations.cpp 编译时默认并不包含构建目录，
# 会报 "mqttcore_appmqttTest.h: No such file or directory"。
# 把构建目录加进 include 路径即可（顺带也解决了并行构建的先后顺序）。
target_include_directories(appmqttTest PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

include(GNUInstallDirs)
install(TARGETS appmqttTest
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# ============================================================================
# 测试：ctest 一键跑完全部逻辑层验证
#
#   cmake --build build_verify
#   ctest --test-dir build_verify --output-on-failure
#
# 两个测试都直接驱动真实实现，不复制业务公式：
#   logic_check       —— 走 MqttConnection 收到的同一条路径（onRawMessage → Code 解码）
#   alarm_list_logic  —— 用 Node 复刻 ListModel 语义，验证 QML 侧的列表管理逻辑
#
# 之所以要 Node 那个：QML 的绑定失效（setProperty 不触发 countChanged）
# 在 C++ 侧测不出来，只能在模拟 ListModel 语义的环境里验证。
# ============================================================================
enable_testing()

add_executable(logic_check tests/logic_check.cpp)
target_link_libraries(logic_check PRIVATE mqttcore)
set_target_properties(logic_check PROPERTIES
    AUTOMOC ON
    # 控制台程序，才能看到 fprintf 输出
    WIN32_EXECUTABLE FALSE
)
add_test(NAME logic_check COMMAND logic_check)

# ---- QML 列表逻辑（需要 node，找不到就跳过并在配置阶段提示）----
find_program(NODE_EXECUTABLE NAMES node node.exe
    HINTS "$ENV{ProgramFiles}/nodejs"
    DOC "Node.js，用于运行 QML 列表逻辑验证"
)

if(NODE_EXECUTABLE)
    add_test(NAME alarm_list_logic
        COMMAND ${NODE_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/alarm_logic_check.js
    )
    message(STATUS "alarm_list_logic 测试已启用: ${NODE_EXECUTABLE}")
else()
    message(WARNING "未找到 node，跳过 alarm_list_logic 测试（QML 列表逻辑验证）")
endif()

# ---- 对话框开关回归：验证 open/close 不报绑定循环、不崩 ----
# 不链接 appmqttTest（可执行目标不能被链接），改用同构探针 QML。
# 探针路径通过编译定义注入，避免测试依赖工作目录。
add_executable(dialog_selftest tests/dialog_selftest.cpp)
target_include_directories(dialog_selftest PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(dialog_selftest PRIVATE Qt6::Quick Qt6::QuickControls2)
target_compile_definitions(dialog_selftest PRIVATE
    QML_PROBE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/probes/dialog_probe.qml"
)
set_target_properties(dialog_selftest PROPERTIES
    AUTOMOC ON
    WIN32_EXECUTABLE FALSE      # 控制台程序，否则 stderr 全丢
)
add_test(NAME dialog_selftest COMMAND dialog_selftest)

# ---- 启动/退出冒烟：加载真实 Main.qml，跑一会儿再主动退出 ----
#
# 覆盖的是「点叉号关窗 → 引擎析构 → 崩溃」这条路径。
# 曾经的 bug：AppMannager / DeviceModel 是 QML 单例，但 create() 返回的是
# 函数内静态对象的地址。QML 引擎默认认为工厂返回的对象归自己所有，
# 析构时对它执行 delete —— 对静态对象 delete 直接破坏堆：
#     Critical error detected c0000374（HEAP CORRUPTION）
# 现在两个 create() 都声明了 CppOwnership，这个测试守着它别再犯。
#
# 关键点：必须走和主程序完全相同的类型注册路径（静态注册），
# 不能手写 qmlRegisterSingletonType —— 那个 API 会无视 nullptr 所有权设置。
add_executable(app_smoke tests/app_smoke.cpp)
add_dependencies(app_smoke appmqttTest)
target_sources(app_smoke PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/.rcc/qrc_appmqttTest_raw_qml_0.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/.rcc/qrc_qmake_mqttTest.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/appmqtttest_qmltyperegistrations.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/mqttcore_appmqttTest.cpp)
target_include_directories(app_smoke PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(app_smoke PRIVATE Qt6::Quick Qt6::QuickControls2 mqttcore)
set_target_properties(app_smoke PROPERTIES
    AUTOMOC ON
    WIN32_EXECUTABLE FALSE      # 控制台程序，否则 stderr 全丢
)
add_test(NAME app_smoke COMMAND app_smoke)

