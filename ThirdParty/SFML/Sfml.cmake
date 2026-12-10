# SFML 3.1.0 (build officiel vc17, 64 bits, en DLL) : modules System, Window, Graphics.
# Un projet l'utilise avec : target_link_libraries(MonProjet PRIVATE sfml-graphics)

set(SFML_ROOT "${CMAKE_CURRENT_LIST_DIR}")

foreach(_module IN ITEMS system window graphics)
	add_library(sfml-${_module} SHARED IMPORTED)
	set_target_properties(sfml-${_module} PROPERTIES
		INTERFACE_INCLUDE_DIRECTORIES "${SFML_ROOT}/include"
		IMPORTED_CONFIGURATIONS "DEBUG;RELEASE"
		IMPORTED_IMPLIB_DEBUG "${SFML_ROOT}/lib/sfml-${_module}-d.lib"
		IMPORTED_LOCATION_DEBUG "${SFML_ROOT}/bin/sfml-${_module}-d-3.dll"
		IMPORTED_IMPLIB_RELEASE "${SFML_ROOT}/lib/sfml-${_module}.lib"
		IMPORTED_LOCATION_RELEASE "${SFML_ROOT}/bin/sfml-${_module}-3.dll"
		MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release
		MAP_IMPORTED_CONFIG_MINSIZEREL Release)
endforeach()

set_target_properties(sfml-window PROPERTIES INTERFACE_LINK_LIBRARIES sfml-system)
set_target_properties(sfml-graphics PROPERTIES INTERFACE_LINK_LIBRARIES "sfml-window;sfml-system")
