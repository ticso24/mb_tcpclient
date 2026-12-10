cmake_minimum_required(VERSION 3.31)

project("mb_tcpclient"
	VERSION 0.11
	LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

include(GNUInstallDirs)

# minimum library versions, bwctmb::bwctmb brings bwct::bwct and all
# its dependencies
find_package(bwct 0.23 REQUIRED)
find_package(bwctmb 0.22 REQUIRED)

add_executable(${PROJECT_NAME})

target_sources(${PROJECT_NAME}
	PRIVATE
		src/mb_tcpclient.cc
)

target_link_libraries(${PROJECT_NAME}
	PRIVATE
		bwctmb::bwctmb
)

install(TARGETS ${PROJECT_NAME}
	RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
