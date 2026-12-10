# 예제 (설치되지 않는다). docs/QUICKSTART.md 가 quickstart.cpp 를 설명한다.
add_executable(CytorytaExampleQuickstart quickstart.cpp)
target_link_libraries(CytorytaExampleQuickstart PRIVATE Cytoryta::World Cytoryta::Command cytoryta_warnings)
set_target_properties(CytorytaExampleQuickstart PROPERTIES FOLDER "Cytoryta/Examples")

add_executable(CytorytaExampleSimulation simulation.cpp)
target_link_libraries(CytorytaExampleSimulation PRIVATE Cytoryta::Core cytoryta_warnings cytoryta_deterministic_fp)
set_target_properties(CytorytaExampleSimulation PROPERTIES FOLDER "Cytoryta/Examples")

if(CYTORYTA_BUILD_TESTS)
    add_test(NAME ExampleQuickstart COMMAND CytorytaExampleQuickstart)
    add_test(NAME ExampleSimulation COMMAND CytorytaExampleSimulation)
    set_tests_properties(ExampleQuickstart ExampleSimulation PROPERTIES LABELS "example")
endif()
