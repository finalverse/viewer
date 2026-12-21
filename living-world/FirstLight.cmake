# Opt-in co-build using the chapter's pinned engine. The normal renderer's
# historical source/OGRE lock and standalone target remain separate.
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(SDL3 CONFIG REQUIRED)
add_executable(living-first-light "${CMAKE_CURRENT_LIST_DIR}/render.cpp")
target_compile_features(living-first-light PRIVATE cxx_std_23)
target_compile_definitions(living-first-light PRIVATE FINALVERSE_FIRST_LIGHT)
target_include_directories(living-first-light SYSTEM PRIVATE
 "${STORM}/include" "${STORM}/third_party/rapidjson/include" "${STORM}/third_party/ogre-next/OgreMain/include"
 "${STORM_OGRE_BUILD_DIR}/third_party/ogre-next/include")
target_link_libraries(living-first-light PRIVATE first_light SDL3::SDL3 OpenSSL::Crypto)
# Link the shadow adapter on the engine side to avoid loading two copies of
# OGRE's Objective-C window classes in the same process.
target_sources(first_light PRIVATE "${CMAKE_CURRENT_LIST_DIR}/shadows.cpp")
target_include_directories(first_light SYSTEM PRIVATE "${STORM}/third_party/ogre-next/OgreMain/include"
 "${STORM_OGRE_BUILD_DIR}/third_party/ogre-next/include")
