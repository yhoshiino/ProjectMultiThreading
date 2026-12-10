# ============================================================
# PROJET 09 - CMAKE
# ============================================================
#
# Générer la solution Visual Studio (dans le dossier build) :
#     cmake --preset vs2022
# puis ouvrir build/Projet09.sln, ou compiler en ligne de commande :
#     cmake --build --preset release
#
# Chaque dossier 09_* présent à côté de ce fichier devient un projet.
# Les fichiers sont trouvés tout seuls (GLOB_RECURSE) : ajouter un .h ou un .cpp dans un dossier
# du projet suffit, il apparaît dans le même dossier de l'Explorateur de solutions.

cmake_minimum_required(VERSION 3.21)
project(Projet09 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
	message(FATAL_ERROR "SFML est fourni en 64 bits uniquement : generer en x64 (cmake --preset vs2022).")
endif()

set(CMAKE_CONFIGURATION_TYPES Debug Release CACHE STRING "" FORCE)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

include(ThirdParty/SFML/Sfml.cmake)
include(cmake/Projet09.cmake)

file(GLOB _projects LIST_DIRECTORIES true "${CMAKE_CURRENT_SOURCE_DIR}/09_*")
foreach(_project IN LISTS _projects)
	if(IS_DIRECTORY "${_project}" AND EXISTS "${_project}/CMakeLists.txt")
		add_subdirectory("${_project}")
		get_filename_component(_name "${_project}" NAME)
		if(NOT _startup)
			set(_startup ${_name}) # Le premier projet est celui que F5 lance
		endif()
	endif()
endforeach()
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT ${_startup})
