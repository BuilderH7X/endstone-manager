cmake_minimum_required(VERSION 3.21)
project(EndstoneManager VERSION 2.0.0 LANGUAGES C CXX)

include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(miniz
    URL https://codeload.github.com/richgel999/miniz/tar.gz/refs/tags/3.1.2
    URL_HASH SHA256=98468f8924934b723276680f85238b6c78bf1f8b49b4459cc9b7214a20e2e9fb)
FetchContent_Declare(yaml-cpp
    URL https://codeload.github.com/jbeder/yaml-cpp/tar.gz/refs/tags/0.8.0
    URL_HASH SHA256=fbe74bbdcee21d656715688706da3c8becfd946d92cd44705cc6098bb23b3a16)
FetchContent_Declare(tomlplusplus
    URL https://codeload.github.com/marzer/tomlplusplus/tar.gz/refs/tags/v3.4.0
    URL_HASH SHA256=8517f65938a4faae9ccf8ebb36631a38c1cadfb5efa85d9a72e15b9e97d25155)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(miniz yaml-cpp tomlplusplus)

find_package(Qt6 6.5 REQUIRED COMPONENTS Concurrent Network Widgets Svg OPTIONAL_COMPONENTS Multimedia)
option(ENDSTONE_RELEASE_BUILD "Require components shipped in official packages" OFF)
if(ENDSTONE_RELEASE_BUILD AND (Qt6_VERSION VERSION_LESS "6.12.1" OR NOT TARGET Qt6::Multimedia))
    message(FATAL_ERROR "Official packages require Qt 6.12.1 or newer and Qt Multimedia")
endif()
qt_standard_project_setup()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

qt_add_executable(EndstoneManager WIN32
    src/main.cpp
    src/ui/Language.cpp
    src/console/ConsolePreferences.cpp
    src/console/LogEntry.cpp
    src/console/LogExport.cpp
    src/console/LogQuery.cpp
    src/console/LogWriter.cpp
    src/ipc/CompanionConnection.cpp
    src/ipc/OptimizerConnection.cpp
    src/ipc/OptimizerConnection.hpp
    src/monitoring/MonitoringService.cpp
    src/monitoring/LagIncidents.cpp
    src/monitoring/ResourceSample.cpp
    src/players/PlayerRecords.cpp
    src/platform/ProcessTree.cpp
    src/platform/WindowsResources.cpp
    src/platform/MulticoreMonitor.cpp
    src/server/ServerDefinition.cpp
    src/server/ServerManager.cpp
    src/server/ServerManager.hpp
    src/server/ServerProcess.cpp
    src/server/ServerProcess.hpp
    src/server/BedrockQuery.cpp
    src/server/BedrockQuery.hpp
    src/services/ServerInstaller.cpp
    src/services/LeviLaminaPlan.cpp
    src/services/HttpTransport.cpp
    src/services/HttpTransport.hpp
    src/services/LoaderMigration.cpp
    src/services/ConnectionPreflight.cpp
    src/services/Gamerules.cpp
    src/services/CompanionInstaller.cpp
    src/services/DesktopNotifier.cpp
    src/services/DesktopNotifier.hpp
    src/services/Diagnostics.cpp
    src/services/NotificationService.cpp
    src/services/NotificationService.hpp
    src/services/WindowWatchdog.cpp
    src/content/PackageArchive.cpp
    src/content/ContentTransaction.cpp
    src/content/BedrockPacks.cpp
    src/content/CompatibilityEngine.cpp
    src/content/CompatibilityEngine.hpp
    src/content/ContentProvenance.cpp
    src/content/ContentProviderBoundary.hpp
    src/content/providers/ProviderShared.hpp
    src/content/providers/ProviderShared.cpp
    src/content/providers/McpedlProvider.hpp
    src/content/providers/McpedlProvider.cpp
    src/content/providers/CurseForgeProvider.hpp
    src/content/providers/CurseForgeProvider.cpp
    src/content/ContentInventory.hpp
    src/content/ContentInventory.cpp
    src/content/DependencyGraph.cpp
    src/content/Plugins.cpp
    src/services/Downloads.cpp
    src/services/LipManager.cpp
    src/services/LoaderCapabilities.cpp
    src/services/CompatibilityBridge.cpp
    src/services/UpdateRegistry.cpp
    src/services/ReleaseNotesSanitizer.cpp
    src/services/ReleaseNotesSanitizer.hpp
    src/services/UpdateEngine.cpp
    src/services/UpdateEngine.hpp
    src/services/SelfUpdater.cpp
    src/services/SelfUpdater.hpp
    src/services/RuntimeUpdater.cpp
    src/services/RuntimeUpdater.hpp
    src/services/ExtensionRegistry.cpp
    src/services/CommandSchema.cpp
    src/services/HookDiagnostics.cpp
    src/services/BenchmarkCenter.cpp
    src/services/OptimizerIntegration.cpp
    src/content/Configuration.cpp
    src/content/ConfigSchema.cpp
    src/services/NetworkDoctor.cpp
    src/content/ServerFiles.cpp
    src/content/Worlds.cpp
    src/content/Backups.cpp
    src/content/WorldDatabase.cpp
    src/services/EndKeepService.cpp
    src/services/EndKeepService.hpp
    src/services/Maintenance.cpp
    src/services/ServerHealthSnapshot.cpp
    src/services/ServerHealthSnapshot.hpp
    src/services/ServerInstaller.hpp
    src/ui/MainWindow.cpp
    src/ui/animations/AnimationEngine.cpp
    src/ui/animations/AnimationEngine.hpp
    src/ui/animations/DialogTransition.cpp
    src/ui/animations/DialogTransition.hpp
    src/ui/animations/MotionController.cpp
    src/ui/animations/MotionController.hpp
    src/ui/animations/PageTransition.cpp
    src/ui/animations/VisualEffects.cpp
    src/ui/animations/VisualEffects.hpp
    src/ui/components/Artwork.cpp
    src/ui/components/CommandPalette.cpp
    src/ui/components/CommandPalette.hpp
    src/ui/components/ControlFeedback.cpp
    src/ui/components/ControlFeedback.hpp
    src/ui/components/Controls.cpp
    src/ui/components/DashboardWidgets.cpp
    src/ui/components/DashboardWidgets.hpp
    src/ui/components/EndKeepCard.cpp
    src/ui/components/EndKeepCard.hpp
    src/ui/components/NotificationCenter.cpp
    src/ui/components/NotificationCenter.hpp
    src/ui/components/WorkspaceKit.cpp
    src/ui/components/SoundManager.cpp
    src/ui/components/SoundManager.hpp
    src/ui/animations/FeedbackParticles.cpp
    src/ui/components/PerformanceGraph.cpp
    src/ui/components/Sidebar.cpp
    src/ui/pages/Dashboard.cpp
    src/ui/pages/Files.cpp
    src/ui/pages/Worlds.cpp
    src/ui/pages/MaintenancePage.cpp
    src/ui/pages/ConsolePage.cpp
    src/ui/pages/ConsoleSettings.cpp
    src/ui/pages/CompanionSettings.cpp
    src/ui/pages/ConsoleView.cpp
    src/content/ImportReview.cpp
    src/ui/pages/ImportPage.cpp
    src/ui/pages/CompatibilityPage.cpp
    src/ui/pages/CompatibilityPage.hpp
    src/ui/pages/AddonPortalPage.cpp
    src/ui/pages/AddonPortalPage.hpp
    src/ui/pages/ContentPage.cpp
    src/ui/pages/ContentWorkspace.cpp
    src/ui/pages/ConfigurationPage.cpp
    src/ui/pages/ConfigurationWorkspace.cpp
    src/ui/pages/ServerPerformance.cpp
    src/ui/pages/PerformanceWorkspace.cpp
    src/ui/pages/SettingsWorkspace.cpp
    src/ui/pages/WorldsWorkspace.cpp
    src/ui/pages/OptimizationPage.cpp
    src/ui/pages/WorldPreparation.cpp
    src/ui/pages/DownloadQueue.cpp
    src/ui/pages/UpdateCenter.cpp
    src/ui/pages/UpdatesPage.cpp
    src/ui/pages/UpdatesPage.hpp
    src/ui/pages/WhatsNewDialog.cpp
    src/ui/pages/WhatsNewDialog.hpp
    src/ui/pages/GamerulesPage.cpp
    src/ui/pages/MonitoringSettings.cpp
    src/ui/pages/MotionSettingsPage.cpp
    src/ui/pages/MotionSettingsPage.hpp
    src/ui/pages/Players.cpp
    src/ui/pages/Servers.cpp
    src/ui/pages/ServerWizard.cpp
    src/ui/pages/NetworkDoctorDialog.cpp
    src/ui/pages/NotificationSettingsPage.cpp
    src/ui/pages/NotificationSettingsPage.hpp
    src/ui/pages/Settings.cpp
    src/ui/pages/SoundSettingsPage.cpp
    src/ui/pages/SoundSettingsPage.hpp
    src/ui/pages/TypographySettingsPage.cpp
    src/ui/pages/TypographySettingsPage.hpp
    src/ui/pages/DiagnosticsCenter.cpp
    src/ui/pages/ReleaseInfo.cpp
    src/ui/themes/DesignTokens.hpp
    src/ui/themes/Theme.cpp
    src/ui/themes/TypographyManager.cpp
    src/ui/themes/TypographyManager.hpp
)
target_include_directories(EndstoneManager PRIVATE src shared)
target_compile_definitions(EndstoneManager PRIVATE MINIZ_NO_ZLIB_COMPATIBLE_NAMES)
target_link_libraries(EndstoneManager PRIVATE Qt6::Concurrent Qt6::Network Qt6::Widgets Qt6::Svg
    miniz yaml-cpp::yaml-cpp tomlplusplus::tomlplusplus)
if(TARGET Qt6::Multimedia)
    target_link_libraries(EndstoneManager PRIVATE Qt6::Multimedia)
    target_compile_definitions(EndstoneManager PRIVATE ENDSTONE_HAS_MULTIMEDIA)
endif()
if(WIN32)
    enable_language(RC)
    configure_file(resources/icons/application.rc.in "${CMAKE_CURRENT_BINARY_DIR}/application.rc" @ONLY)
    target_sources(EndstoneManager PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/application.rc")
    target_include_directories(EndstoneManager PRIVATE resources/branding)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/application.rc" PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/branding/endstone_manager.ico")
    target_link_libraries(EndstoneManager PRIVATE psapi bcrypt iphlpapi ws2_32 ole32 advapi32 wintrust)
endif()
target_compile_definitions(EndstoneManager PRIVATE ENDSTONE_VERSION="${PROJECT_VERSION}")
if(MSVC)
    target_compile_options(EndstoneManager PRIVATE /W4 /utf-8 /Oi /Gy /MP)
    target_link_options(EndstoneManager PRIVATE $<$<CONFIG:Release>:/OPT:REF;/OPT:ICF>)
else()
    target_compile_options(EndstoneManager PRIVATE -Wall -Wextra -Wpedantic $<$<CONFIG:Release>:-ffunction-sections;-fdata-sections>)
    target_link_options(EndstoneManager PRIVATE $<$<CONFIG:Release>:-Wl,--gc-sections>)
endif()

add_executable(EndstoneManagerUpdater src/updater/PortableUpdaterMain.cpp)
set_target_properties(EndstoneManagerUpdater PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF)
if(WIN32)
    target_compile_definitions(EndstoneManagerUpdater PRIVATE UNICODE _UNICODE)
    target_link_libraries(EndstoneManagerUpdater PRIVATE shell32)
endif()
if(MSVC)
    target_compile_options(EndstoneManagerUpdater PRIVATE /W4 /utf-8 /Oi /Gy /MP)
    target_link_options(EndstoneManagerUpdater PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup $<$<CONFIG:Release>:/OPT:REF;/OPT:ICF>)
else()
    target_compile_options(EndstoneManagerUpdater PRIVATE -Wall -Wextra -Wpedantic)
endif()

qt_add_resources(EndstoneManager "interface"
    PREFIX "/"
    BASE resources
    FILES resources/styles/interface.qss resources/icons/interface.svg resources/icons/chevron_down_dark.svg resources/icons/chevron_down_light.svg resources/branding/logo.svg
          resources/branding/icon_master.png resources/branding/icon_32.png resources/branding/icon_64.png
          resources/branding/icon_128.png resources/branding/icon_256.png
        resources/artwork/dashboard_landscape.jpg resources/artwork/sidebar_voxel_cave.jpg
        resources/artwork/world_overworld.jpg resources/artwork/world_nether.jpg resources/artwork/world_end.jpg
        resources/artwork/server_default.png
        resources/artwork/empty_servers.png resources/artwork/empty_players.png resources/artwork/empty_plugins.png
        resources/artwork/empty_addons.png resources/artwork/empty_worlds.png resources/artwork/empty_backups.png
        resources/artwork/empty_files.png resources/artwork/empty_companion.png resources/artwork/empty_performance.png
        resources/artwork/empty_scheduler.png
)
set_source_files_properties(resources/interface-translations.json PROPERTIES QT_RESOURCE_ALIAS "interface.json")
qt_add_resources(EndstoneManager "translations" PREFIX "/translations" FILES resources/interface-translations.json)
file(GLOB_RECURSE endstone_sound_files CONFIGURE_DEPENDS "resources/audio/*.wav")
qt_add_resources(EndstoneManager "sound_effects" PREFIX "/" BASE resources
    FILES ${endstone_sound_files} resources/audio/manifest.json)
file(GLOB endstone_player_faces CONFIGURE_DEPENDS "resources/artwork/player_faces/*.png")
qt_add_resources(EndstoneManager "player_faces" PREFIX "/" BASE resources
    FILES ${endstone_player_faces})
qt_add_resources(EndstoneManager "fonts" PREFIX "/" BASE resources
    FILES
        resources/fonts/Poppins-Regular.ttf
        resources/fonts/Poppins-Bold.ttf
        resources/fonts/Inter-Variable.ttf
        resources/fonts/Manrope-Variable.ttf
        resources/fonts/Outfit-Variable.ttf
        resources/fonts/NotoSans-Variable.ttf
        resources/fonts/NotoSansArabic-Variable.ttf
        resources/fonts/JetBrainsMono-Variable.ttf
)

include(CTest)
if(BUILD_TESTING)
    add_executable(EndstoneServerFixture tests/ServerFixture.cpp)
    target_sources(EndstoneManager PRIVATE tests/Phase1Smoke.cpp tests/Phase2Integration.cpp tests/Phase3Console.cpp
        tests/Phase4Monitoring.cpp tests/Phase5Protocol.cpp tests/Phase6Content.cpp tests/Phase7Workspace.cpp
        tests/Phase8Maintenance.cpp tests/Phase9Polish.cpp
        tests/Phase11ContentManagement.cpp tests/Phase12Configuration.cpp tests/Phase13SetupNetwork.cpp
        tests/Phase14Performance.cpp tests/Phase15CompanionLip.cpp tests/Phase16CompatibilityBridge.cpp
        tests/Phase17AdvancedManagement.cpp tests/Phase18Stage1Fixes.cpp tests/Phase19Stage2ContentRepair.cpp
        tests/Phase20Stage3Updates.cpp tests/Phase21Stage4DesignMotion.cpp
        tests/Phase22Stage5Redesign.cpp tests/Phase23Stage6ReleaseCandidate.cpp
        tests/Phase24ModernizationStage1.cpp tests/Phase25ModernizationStage2.cpp
        tests/Phase26ModernizationStage3.cpp tests/Phase27ModernizationStage4.cpp
        tests/Phase28ModernizationStage5.cpp
        tests/Phase29ModernizationStage6.cpp
        tests/Phase30ModernizationStage7.cpp
        tests/Phase31ModernizationStage8.cpp
        tests/Phase32ModernizationStage9.cpp
        tests/Phase33ModernizationStage10.cpp
        tests/Phase34ContentProviders.cpp
        tests/Phase35UxPolishVfx.cpp
        tests/Phase36OptimizerIntegration.cpp)
    target_compile_definitions(EndstoneManager PRIVATE ENDSTONE_SMOKE_TEST)
    add_test(NAME phase1-smoke COMMAND EndstoneManager --smoke-test $<TARGET_FILE:EndstoneServerFixture>)
    add_test(NAME phase2-process COMMAND EndstoneManager --process-test $<TARGET_FILE:EndstoneServerFixture>)
    add_test(NAME phase3-console COMMAND EndstoneManager --console-test $<TARGET_FILE:EndstoneServerFixture>)
    set_tests_properties(phase1-smoke phase2-process phase3-console PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 65)
    add_test(NAME phase3-benchmark COMMAND EndstoneManager --console-test $<TARGET_FILE:EndstoneServerFixture> --benchmark)
    add_test(NAME phase4-console-benchmark COMMAND EndstoneManager --console-test $<TARGET_FILE:EndstoneServerFixture> --benchmark --monitoring)
    add_test(NAME phase4-monitoring COMMAND EndstoneManager --monitor-test $<TARGET_FILE:EndstoneServerFixture>)
    add_test(NAME phase4-cadence COMMAND EndstoneManager --monitor-test $<TARGET_FILE:EndstoneServerFixture> --cadence)
    set_tests_properties(phase3-benchmark phase4-console-benchmark PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS "benchmark" RUN_SERIAL ON TIMEOUT 100)
    set_tests_properties(phase4-monitoring phase4-cadence PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" RUN_SERIAL ON TIMEOUT 120)
    add_test(NAME phase5-protocol COMMAND EndstoneManager --bridge-protocol)
    add_test(NAME phase5-player-model COMMAND EndstoneManager --player-model)
    add_test(NAME phase6-content COMMAND EndstoneManager --content-test)
    add_test(NAME phase7-workspace COMMAND EndstoneManager --workspace-test)
    add_test(NAME phase8-maintenance COMMAND EndstoneManager --maintenance-test)
    add_test(NAME live-database-backup COMMAND EndstoneManager --live-database-test $<TARGET_FILE:EndstoneServerFixture>)
    add_test(NAME phase9-polish COMMAND EndstoneManager --polish-test)
    add_test(NAME phase11-content-management COMMAND EndstoneManager --content-management-test)
    add_test(NAME phase12-configuration COMMAND EndstoneManager --configuration-test)
    add_test(NAME phase13-setup-network COMMAND EndstoneManager --setup-network-test)
    add_test(NAME phase14-performance COMMAND EndstoneManager --performance-test)
    add_test(NAME phase15-companion-lip COMMAND EndstoneManager --companion-lip-test)
    add_test(NAME phase16-compatibility-bridge COMMAND EndstoneManager --compatibility-bridge-test)
    add_test(NAME phase17-advanced-management COMMAND EndstoneManager --advanced-management-test)
    add_test(NAME phase18-stage1-fixes COMMAND EndstoneManager --stage1-test)
    add_test(NAME phase19-stage2-content-repair COMMAND EndstoneManager --stage2-test)
    add_test(NAME phase20-stage3-updates COMMAND EndstoneManager --stage3-test $<TARGET_FILE:EndstoneServerFixture> $<TARGET_FILE:EndstoneManagerUpdater>)
    add_test(NAME phase21-stage4-design-motion COMMAND EndstoneManager --stage4-test)
    add_test(NAME phase22-stage5-redesign COMMAND EndstoneManager --stage5-test)
    add_test(NAME phase23-stage6-rc COMMAND EndstoneManager --stage6-test)
    add_test(NAME phase24-modernization-stage1 COMMAND EndstoneManager --modernization-stage1-test)
    add_test(NAME phase25-modernization-stage2 COMMAND EndstoneManager --modernization-stage2-test)
    add_test(NAME phase26-modernization-stage3 COMMAND EndstoneManager --modernization-stage3-test)
    add_test(NAME phase27-modernization-stage4 COMMAND EndstoneManager --modernization-stage4-test)
    add_test(NAME phase28-modernization-stage5 COMMAND EndstoneManager --modernization-stage5-test)
    add_test(NAME phase29-modernization-stage6 COMMAND EndstoneManager --modernization-stage6-test)
    add_test(NAME phase30-modernization-stage7 COMMAND EndstoneManager --modernization-stage7-test)
    add_test(NAME phase31-modernization-stage8 COMMAND EndstoneManager --modernization-stage8-test)
    add_test(NAME phase32-modernization-stage9 COMMAND EndstoneManager --modernization-stage9-test)
    add_test(NAME phase33-modernization-stage10 COMMAND EndstoneManager --modernization-stage10-test)
    add_test(NAME phase34-content-providers COMMAND EndstoneManager --content-providers-test)
    add_test(NAME phase35-ux-polish-vfx COMMAND EndstoneManager --ux-polish-vfx-test)
    add_test(NAME phase36-optimizer-integration COMMAND EndstoneManager --optimizer-integration-test)
    set_tests_properties(phase36-optimizer-integration PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 45)
    set_tests_properties(phase11-content-management phase12-configuration phase13-setup-network phase14-performance phase15-companion-lip phase16-compatibility-bridge phase17-advanced-management phase18-stage1-fixes phase19-stage2-content-repair phase20-stage3-updates phase21-stage4-design-motion phase22-stage5-redesign phase23-stage6-rc phase24-modernization-stage1 phase25-modernization-stage2 phase26-modernization-stage3 phase27-modernization-stage4 phase28-modernization-stage5 phase29-modernization-stage6 phase30-modernization-stage7 phase31-modernization-stage8 phase32-modernization-stage9 phase33-modernization-stage10 phase34-content-providers phase35-ux-polish-vfx PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
    foreach(scale IN ITEMS 1.25 2.0)
        add_test(NAME phase9-polish-scale-${scale} COMMAND EndstoneManager --polish-test)
        set_tests_properties(phase9-polish-scale-${scale} PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=${scale}" TIMEOUT 35)
    endforeach()
    add_test(NAME release-check COMMAND EndstoneManager --release-test)
    add_test(NAME interface-translations COMMAND EndstoneManager --translation-test)
    set_tests_properties(release-check interface-translations PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(Python3 3.8 QUIET COMPONENTS Interpreter)
        if(Python3_Interpreter_FOUND)
            add_test(NAME linux-crash-cleanup COMMAND Python3::Interpreter
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/LinuxCrashCleanup.py" $<TARGET_FILE:EndstoneManager>)
            set_tests_properties(linux-crash-cleanup PROPERTIES TIMEOUT 15)
        endif()
    elseif(WIN32)
        add_test(NAME windows-backup-crash-cleanup COMMAND EndstoneManager --backup-manager-crash-test $<TARGET_FILE:EndstoneServerFixture>)
        set_tests_properties(windows-backup-crash-cleanup PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 35)
    endif()
    add_test(NAME phase9-interaction COMMAND EndstoneManager --polish-interaction $<TARGET_FILE:EndstoneServerFixture> 2)
    set_tests_properties(phase6-content phase7-workspace phase8-maintenance phase9-polish phase9-interaction live-database-backup PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
    set_tests_properties(phase5-protocol phase5-player-model PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    set(ENDSTONE_TEST_PYTHON "" CACHE FILEPATH "Python for opt-in official Endstone integration tests")
    if(ENDSTONE_TEST_PYTHON)
        add_test(NAME endstone-pip COMMAND EndstoneManager --endstone-test "${ENDSTONE_TEST_PYTHON}" --bedrock)
        add_test(NAME endstone-bundle COMMAND EndstoneManager --endstone-test "${ENDSTONE_TEST_PYTHON}" --bundle)
        add_test(NAME endstone-quick-setup COMMAND EndstoneManager --endstone-test "${ENDSTONE_TEST_PYTHON}" --bedrock --portable-setup)
        set_tests_properties(endstone-pip endstone-bundle endstone-quick-setup PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS "endstone-online" RUN_SERIAL ON TIMEOUT 550)
        set(ENDSTONE_TEST_COMPANION "" CACHE FILEPATH "Optional local Endstone Manager bridge DLL")
        if(ENDSTONE_TEST_COMPANION)
            add_test(NAME endstone-bridge COMMAND EndstoneManager --endstone-test "${ENDSTONE_TEST_PYTHON}"
                --bedrock --bridge "${ENDSTONE_TEST_COMPANION}")
            set_tests_properties(endstone-bridge PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS "endstone-online;companion" RUN_SERIAL ON TIMEOUT 550)
        endif()
    endif()
endif()
