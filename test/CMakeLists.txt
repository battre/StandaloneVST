enable_testing()

add_executable(StandaloneVSTTest
  main.cpp
  AppConfigAndClonerTest.cpp
)

target_link_libraries(StandaloneVSTTest PRIVATE
  standalonevst::standalone_vst
  juce::juce_audio_devices
  juce::juce_cryptography
  GTest::gtest
)

if(APPLE)
  target_link_libraries(StandaloneVSTTest PRIVATE
    "-framework CoreAudioKit"
    "-framework AudioUnit"
    "-framework AudioToolbox"
    "-framework CoreAudio"
    "-framework Cocoa"
  )
elseif(WIN32)
  target_link_libraries(StandaloneVSTTest PRIVATE
    ole32
    shell32
  )
endif()

target_compile_definitions(StandaloneVSTTest PRIVATE
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
)

target_include_directories(StandaloneVSTTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../standalone_vst
  ${CMAKE_SOURCE_DIR}
)

include(GoogleTest)

if(CMAKE_GENERATOR STREQUAL "Xcode")
  gtest_discover_tests(StandaloneVSTTest
    DISCOVERY_TIMEOUT 60
    DISCOVERY_MODE PRE_TEST
  )
else()
  gtest_discover_tests(StandaloneVSTTest)
endif()
