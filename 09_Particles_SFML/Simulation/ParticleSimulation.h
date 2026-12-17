#pragma once

#include <cstdint>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "Common/SfmlHud.h"
#include "Common/ThreadPool.h"
#include "Simulation/ContactStats.h"
#include "Simulation/ParticleGrid.h"
#include "Simulation/ParticleTypes.h"

using namespace std;

/*
* ============================================================
* SUJET 1 - PARTICULES : LA SIMULATION (MONO ou MULTI-THREAD)
* ============================================================
*
* Des dizaines de milliers de particules tombent dans une boîte et se poussent les unes les autres.
* Deux matériaux : le SABLE, et la GLU (le premier quart des particules créées), dont les grains s'attirent à distance.
*
* Une frame = 8 sous-pas. Chaque sous-pas :
*   1. Integration : la gravité, la turbulence et la souris déplacent chaque particule (intégration de Verlet)
*   2. Grille      : on range les particules dans une grille, pour ne tester que les voisines
*   3. Collisions  : deux particules qui se chevauchent sont écartées, puis on les garde dans la boîte
*   4. Cohesion    : les grains de glu proches s'attirent (un sous-pas sur deux)
* Le dessin est fait par ParticleRenderer.
*
* MULTITHREAD : chaque étape découpe les particules en lots de taille FIXE (BATCH_SIZE) et les confie au pool.
* Les lots ne dépendent pas du nombre de threads : le résultat est identique en mono et en multi.
* Intégration : un lot n'écrit que dans SES particules. Collisions et cohésion : la grille est parcourue par lignes
* de cellules, en plusieurs passes, de sorte que deux lignes traitées en même temps ne partagent aucune particule.
*/
class ParticleSimulation
{
public:
	ParticleSimulation(const SimulationSettings& _settings, const unsigned int _seed);

	void Reset(const int _count);
	void AddParticles(const int _count);

	/* Le mode et le nombre de threads choisis au clavier */
	void SetThreading(const bool _multithreaded, const int _threadCount);
	string GetModeLabel() const;

	void Step(const float _deltaTime, const MouseInput& _mouse, FrameProfile& _profile);

	ThreadPool& GetPool() const // Le rendu utilise le même pool
	{
		return *pool;
	}

	const vector<Particle>& GetParticles() const
	{
		return particles;
	}

	const SimulationSettings& GetSettings() const
	{
		return settings;
	}

	float GetLastSubDeltaTime() const
	{
		return lastSubDeltaTime;
	}

	string GetStatsLine() const
	{
		return stats.GetLine();
	}

	int GetCount() const
	{
		return static_cast<int>(particles.size());
	}

	uint64_t GetChecksum() const; // Empreinte des particules : deux simulations identiques ont la même


	bool multithreaded = false;


private:
	/* Les 4 étapes d'un sous-pas : elles découpent le travail en lots et attendent la fin */
	void Integrate(const float _subDeltaTime, const MouseInput& _mouse);
	void BuildGrid();
	void SortParticlesByCell(); // OPTI : range les particules en mémoire dans l'ordre des cellules
	void SolveCollisions();
	void ApplyCohesion();

	/* Le travail d'UN lot [_begin, _end[ ou d'UNE ligne de cellules */
	void IntegrateRange(const int _batch, const int _begin, const int _end, const float _subDeltaTime, const MouseInput& _mouse);
	void SolveCollisionsRow(const int _cellY, ContactStats::Batch& _batch);
	void ApplyCohesionRow(const int _cellY, const int _cellReach);

	void KeepInWorld(Particle& _particle) const;
	void EnsurePool(); // Crée ou recrée le pool si le mode ou le nombre de threads a changé

	SimulationSettings settings;
	unsigned int seed;
	vector<Particle> particles;
	vector<Particle> sortedParticles; // Tampon du tri, gardé d'une frame à l'autre : plus d'allocation à chaque frame
	float lastSubDeltaTime = 1.0f / 480.0f;
	ContactStats stats;
	ParticleGrid grid; // Taille de cellule = diamètre : deux particules en contact sont dans des cellules voisines

	//micro opti
	const float _mouseRadiusSquared = settings.mouseRadius * settings.mouseRadius;
	const float _minDistance = settings.radius * 2.0f;
	const float _minDistanceSquared = _minDistance * _minDistance;
	const float _reach = _minDistance * settings.gooReach;
	const float _reachSquared = _reach * _reach;
	const float _radius = settings.radius;

	int threadCount = 1;

	/* Multithread */
	static constexpr int BATCH_SIZE = 1024;      // Taille d'un lot : FIXE, indépendante du nombre de threads
	unique_ptr<ThreadPool> pool;                 // 0 thread = mono
	vector<ContactStats::Batch> batchStats;      // Un lot de stats par ligne de cellules : fusionnés dans l'ordre
	uint32_t noiseStep = 0;                      // Change à chaque Integrate : renouvelle la turbulence
};