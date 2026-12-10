#pragma once

#include <string>

using namespace std;

/*
* Debug ou Release : le même code tourne 5 à 20 fois plus lentement en Debug
* (pas d'optimisation, vérifications de la bibliothèque standard à chaque accès).
* Debug sert à poser des points d'arrêt. Pour regarder la fenêtre ou mesurer : Release.
* Vous n'avez pas besoin de modifier ce fichier.
*/
class BuildMode
{
public:
	static bool IsDebug()
	{
#ifdef _DEBUG
		return true;
#else
		return false;
#endif
	}

	/* Ajouté au titre de la fenêtre */
	static string GetTitleSuffix()
	{
		return IsDebug() ? "   [DEBUG : lent, passez en Release pour jouer et mesurer]" : "";
	}
};
