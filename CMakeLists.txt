cmake_minimum_required(VERSION 3.24)
project(OStimDirector VERSION 1.0.0 LANGUAGES CXX)

set(TOOLCHAIN "$ENV{HOME}/Programs/skse-toolchain")
set(COMMONLIB "${TOOLCHAIN}/commonlibsse-ng")

file(GLOB SOURCES CONFIGURE_DEPENDS src/game/*.cpp src/core/*.cpp)
add_library(${PROJECT_NAME} SHARED ${SOURCES})

target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/game/PCH.h)
target_include_directories(${PROJECT_NAME} PRIVATE
	src/game
	src/core
	"${COMMONLIB}/include"
	"${TOOLCHAIN}/deps/DirectXTK"
	"${TOOLCHAIN}/deps/spdlog-install/include"
	"${TOOLCHAIN}/deps"
)
# These must match the CommonLib build, they change class layouts.
target_compile_definitions(${PROJECT_NAME} PRIVATE
	WINVER=0x0601
	_WIN32_WINNT=0x0601
	ENABLE_SKYRIM_SE=1
	SPDLOG_COMPILED_LIB
	WIN32_LEAN_AND_MEAN
	NOMINMAX
	UNICODE
	_UNICODE
	PLUGIN_VERSION="${PROJECT_VERSION}"
)
target_compile_options(${PROJECT_NAME} PRIVATE /EHsc /permissive- /bigobj /Zc:preprocessor /Gy /Gw /Z7 -Wno-everything)
target_link_options(${PROJECT_NAME} PRIVATE /DEBUG /OPT:REF /OPT:ICF)
target_link_libraries(${PROJECT_NAME} PRIVATE
	"${COMMONLIB}/../build/commonlib-se/CommonLibSSE.lib"
	"${TOOLCHAIN}/deps/spdlog-install/lib/spdlog.lib"
	advapi32.lib bcrypt.lib D3D11.lib d3dcompiler.lib dbghelp.lib DXGI.lib ole32.lib version.lib shell32.lib
)
