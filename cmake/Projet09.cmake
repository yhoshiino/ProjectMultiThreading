# Un projet du sujet 09 : tous ses .h et .cpp (dossiers compris), plus les en-têtes de Common.
# Dans Visual Studio, l'Explorateur de solutions reprend les dossiers du disque (source_group TREE).

function(add_projet09 _name)
	file(GLOB_RECURSE _sources CONFIGURE_DEPENDS
		"${CMAKE_CURRENT_SOURCE_DIR}/*.h"
		"${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
	file(GLOB_RECURSE _common CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/Common/*.h")

	add_executable(${_name} ${_sources} ${_common})
	source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${_sources})
	source_group(TREE "${PROJECT_SOURCE_DIR}/Common" PREFIX "Common" FILES ${_common})

	# Les #include partent de la racine du projet ("Simulation/ParticleTypes.h") et de la racine de la solution ("Common/Profiler.h")
	target_include_directories(${_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}")
	target_compile_features(${_name} PRIVATE cxx_std_20)
	target_compile_definitions(${_name} PRIVATE UNICODE _UNICODE _CONSOLE)
	if(MSVC)
		target_compile_options(${_name} PRIVATE /W3 /sdl /permissive-)
	endif()
	target_link_libraries(${_name} PRIVATE sfml-graphics)

	# Lancé depuis Visual Studio : le dossier Resultats est créé dans le dossier du projet, comme avec le .sln
	set_target_properties(${_name} PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

	# Les DLL de SFML sont copiées à côté de l'exécutable
	add_custom_command(TARGET ${_name} POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:${_name}> $<TARGET_FILE_DIR:${_name}>
		COMMAND_EXPAND_LISTS)
endfunction()
