#include "Simulation/ParticleSimulation.h"

#include <algorithm>
#include <cmath>

namespace
{
	/* Mélange (graine, pas, lot) en une graine : chaque lot a son propre flux de nombres aléatoires */
	uint32_t MixSeed(const uint32_t _a, const uint32_t _b, const uint32_t _c)
	{
		uint32_t _h = _a * 0x9E3779B1u;
		_h ^= _b + 0x7F4A7C15u + (_h << 6) + (_h >> 2);
		_h *= 0x85EBCA6Bu;
		_h ^= _c + 0x165667B1u + (_h << 6) + (_h >> 2);
		_h ^= _h >> 16;
		_h *= 0x7FEB352Du;
		_h ^= _h >> 15;
		_h *= 0x846CA68Bu;
		_h ^= _h >> 16;
		return _h;
	}
}

ParticleSimulation::ParticleSimulation(const SimulationSettings& _settings, const unsigned int _seed)
	: settings(_settings), seed(_seed), random(_seed), stats(_settings.radius)
{
	grid.Configure(settings.worldWidth, settings.worldHeight, settings.radius * 2.0f);
	EnsurePool();
}

void ParticleSimulation::Reset(const int _count)
{
	random.seed(seed); // Même graine = même scène : indispensable pour comparer mono et multi
	turbulenceNoise.reset();
	noiseStep = 0;     // Même turbulence après chaque Reset : indispensable pour comparer mono et multi
	particles.clear();
	AddParticles(_count);
}

void ParticleSimulation::AddParticles(const int _count)
{
	/*
	* Les nouvelles particules apparaissent en haut, rangées en lignes SANS se chevaucher :
	* deux particules créées l'une sur l'autre se repousseraient violemment et tout exploserait.
	* Les premières lignes créées sont de la glu, le reste du sable.
	*/
	const float _spacing = settings.radius * 2.0f + 0.5f;
	const int _columns = static_cast<int>((settings.worldWidth - settings.radius * 2.0f) / _spacing);
	const int _rows = static_cast<int>(settings.worldHeight / _spacing);
	const int _gooCount = static_cast<int>(_count * settings.gooFraction);
	uniform_real_distribution<float> _jitter(-0.2f, 0.2f);
	uniform_real_distribution<float> _speed(-0.5f, 0.5f);

	for (int _index = 0; _index < _count; ++_index)
	{
		const int _column = _index % _columns;
		const int _row = (_index / _columns) % _rows;
		Particle _particle;
		_particle.position = { settings.radius + 0.5f + _column * _spacing + _jitter(random), settings.radius + 0.5f + _row * _spacing + _jitter(random) };
		_particle.previousPosition = _particle.position - sf::Vector2f(_speed(random), _speed(random));
		_particle.material = _index < _gooCount ? Material::Goo : Material::Sand;
		particles.push_back(_particle);
	}
}

void ParticleSimulation::SetThreading(const bool _multithreaded, const int _threadCount)
{
	multithreaded = _multithreaded;
	threadCount = _threadCount;
	EnsurePool();
}

void ParticleSimulation::EnsurePool()
{
	/* 0 thread = mono : ParallelFor exécute alors les lots l'un après l'autre sur le thread appelant */
	const int _wanted = multithreaded ? max(threadCount, 1) : 0;
	if (!pool || pool->GetThreadCount() != _wanted)
	{
		pool = make_unique<ThreadPool>(_wanted);
	}
}

string ParticleSimulation::GetModeLabel() const
{
	if (!multithreaded)
	{
		return "Mono";
	}
	return "Multi, " + to_string(threadCount) + " threads";
}

void ParticleSimulation::Step(const float _deltaTime, const MouseInput& _mouse, FrameProfile& _profile)
{
	/* Mono et multi utilisent le MÊME code : seul le nombre de threads du pool change */
	const float _subDeltaTime = _deltaTime / settings.substeps;
	lastSubDeltaTime = _subDeltaTime;
	stats.Reset();
	EnsurePool();

	for (int _substep = 0; _substep < settings.substeps; ++_substep)
	{
		{
			StageScope _scope(_profile, "Integration");
			Integrate(_subDeltaTime, _mouse);
		}
		{
			StageScope _scope(_profile, "Grille");
			BuildGrid();
		}
		{
			StageScope _scope(_profile, "Collisions");
			SolveCollisions();
		}
		{
			StageScope _scope(_profile, "Cohesion");
			ApplyCohesion();
		}
	}
}

/* ------------------------------------------------------------
* Intégration
* ------------------------------------------------------------ */

void ParticleSimulation::Integrate(const float _subDeltaTime, const MouseInput& _mouse)
{
	++noiseStep;
	const int _particleCount = static_cast<int>(particles.size());

	pool->ParallelFor(_particleCount, BATCH_SIZE, [&](const int _batch, const int _begin, const int _end) {
		IntegrateRange(_batch, _begin, _end, _subDeltaTime, _mouse);
		});
}

void ParticleSimulation::IntegrateRange(const int _batch, const int _begin, const int _end, const float _subDeltaTime, const MouseInput& _mouse)
{
	/*
	* Générateur LOCAL au lot : le générateur partagé n'est pas thread-safe et son résultat dépendrait de l'ordre des threads.
	* Même graine + même pas + même lot = mêmes tirages, quel que soit le thread qui exécute le lot.
	*/
	minstd_rand _random(MixSeed(seed, noiseStep, static_cast<uint32_t>(_batch)));
	normal_distribution<float> _noise(0.0f, 1.0f);

	for (int _index = _begin; _index < _end; ++_index)
	{
		Particle& _particle = particles[_index];
		sf::Vector2f _acceleration(0.0f, settings.gravity);

		/* Turbulence : un petit coup aléatoire, différent pour chaque particule et chaque sous-pas */
		_acceleration.x += _noise(_random) * settings.turbulence;
		_acceleration.y += _noise(_random) * settings.turbulence;

		if (_mouse.direction != 0)
		{
			const sf::Vector2f _toMouse = _mouse.position - _particle.position;
			const float _distanceSquared = _toMouse.x * _toMouse.x + _toMouse.y * _toMouse.y;
			if (_distanceSquared < _mouseRadiusSquared && _distanceSquared > 1.0f)
			{
				_acceleration += _toMouse / sqrt(_distanceSquared) * settings.mouseForce * static_cast<float>(_mouse.direction);
			}
		}

		/* Verlet : nouvelle position = position + vitesse + accélération * dt² */
		sf::Vector2f _velocity = (_particle.position - _particle.previousPosition) * settings.damping;

		/* Vitesse plafonnée à un rayon par sous-pas : une particule ne traverse jamais sa voisine */
		const float _stepSquared = _velocity.x * _velocity.x + _velocity.y * _velocity.y;
		if (_stepSquared > settings.radius * settings.radius)
		{
			_velocity *= settings.radius / sqrt(_stepSquared);
		}
		_particle.previousPosition = _particle.position;
		_particle.position += _velocity + _acceleration * (_subDeltaTime * _subDeltaTime);
	}
}

/* ------------------------------------------------------------
* Grille (mono-thread pour l'instant)
* ------------------------------------------------------------ */

void ParticleSimulation::BuildGrid()
{
	grid.Build(static_cast<int>(particles.size()), [this](const int _index) { return particles[_index].position; });
}

/* ------------------------------------------------------------
* Collisions
*
* Phase 1 (en parallèle) : chaque particule LIT les positions (inchangées pendant la phase) et calcule
*   la somme des poussées de ses voisines, qu'elle écrit dans SA case corrections[_index].
* Phase 2 (en parallèle) : chaque particule applique SA correction, puis reste dans la boîte.
* Aucun lot n'écrit dans une particule d'un autre lot : pas de data race, résultat identique en mono et en multi.
* ------------------------------------------------------------ */

void ParticleSimulation::SolveCollisions()
{
	const int _particleCount = static_cast<int>(particles.size());
	const int _batchCount = (_particleCount + BATCH_SIZE - 1) / BATCH_SIZE;

	corrections.resize(_particleCount);
	batchOverlaps.resize(_batchCount);
	for (vector<float>& _overlaps : batchOverlaps)
	{
		_overlaps.clear();
	}

	pool->ParallelFor(_particleCount, BATCH_SIZE, [&](const int _batch, const int _begin, const int _end) {
		SolveCollisionsRange(_batch, _begin, _end);
		});
	pool->ParallelFor(_particleCount, BATCH_SIZE, [&](const int, const int _begin, const int _end) {
		ApplyCorrections(_begin, _end, true);
		});

	/* Fusion des stats dans l'ordre des lots : même ordre qu'en mono, donc même résultat */
	for (const vector<float>& _overlaps : batchOverlaps)
	{
		for (const float _overlap : _overlaps)
		{
			stats.Record(_overlap);
		}
	}
}

void ParticleSimulation::SolveCollisionsRange(const int _batch, const int _begin, const int _end)
{
	for (int _index = _begin; _index < _end; ++_index)
	{
		const int _cellX = grid.CellX(grid.CellOf(_index));
		const int _cellY = grid.CellY(grid.CellOf(_index));
		sf::Vector2f _sum(0.0f, 0.0f);

		/* La cellule de la particule et ses 8 voisines */
		for (int _y = max(_cellY - 1, 0); _y <= min(_cellY + 1, grid.GetRowCount() - 1); ++_y)
		{
			for (int _x = max(_cellX - 1, 0); _x <= min(_cellX + 1, grid.GetColumnCount() - 1); ++_x)
			{
				const int _cell = grid.CellAt(_x, _y);
				for (int _slot = grid.CellBegin(_cell); _slot < grid.CellEnd(_cell); ++_slot)
				{
					const int _other = grid.ItemAt(_slot);
					if (_other == _index)
					{
						continue;
					}

					const sf::Vector2f _delta = particles[_index].position - particles[_other].position;
					const float _distanceSquared = _delta.x * _delta.x + _delta.y * _delta.y;
					if (_distanceSquared < _minDistanceSquared && _distanceSquared > 1e-6f)
					{
						/* Je recule de la moitié du chevauchement : MA part seulement, l'autre calcule la sienne */
						const float _distance = sqrt(_distanceSquared);
						const float _overlap = _minDistance - _distance;
						_sum += _delta / _distance * (0.5f * _overlap);

						if (_other > _index)
						{
							batchOverlaps[_batch].push_back(_overlap); // Chaque paire comptée une seule fois
						}
					}
				}
			}
		}
		corrections[_index] = _sum; // J'écris UNIQUEMENT dans ma case
	}
}

void ParticleSimulation::ApplyCorrections(const int _begin, const int _end, const bool _keepInWorld)
{
	for (int _index = _begin; _index < _end; ++_index)
	{
		particles[_index].position += corrections[_index];
		if (_keepInWorld)
		{
			KeepInWorld(particles[_index]);
		}
	}
}

/* ------------------------------------------------------------
* Cohésion : même principe que les collisions (calcul dans corrections, puis application)
* ------------------------------------------------------------ */

void ParticleSimulation::ApplyCohesion()
{
	const int _particleCount = static_cast<int>(particles.size());
	corrections.resize(_particleCount);

	pool->ParallelFor(_particleCount, BATCH_SIZE, [&](const int, const int _begin, const int _end) {
		ApplyCohesionRange(_begin, _end);
		});
	pool->ParallelFor(_particleCount, BATCH_SIZE, [&](const int, const int _begin, const int _end) {
		ApplyCorrections(_begin, _end, false);
		});
}

void ParticleSimulation::ApplyCohesionRange(const int _begin, const int _end)
{
	/*
	* La glu : deux grains de glu proches (mais pas en contact) s'attirent un peu.
	* La portée dépasse une cellule : on regarde 2 cellules de chaque côté (5 x 5 cellules).
	*/
	const int _cellReach = static_cast<int>(ceil(_reach / grid.GetCellSize()));

	for (int _index = _begin; _index < _end; ++_index)
	{
		sf::Vector2f _sum(0.0f, 0.0f);

		if (particles[_index].material == Material::Goo)
		{
			const int _cellX = grid.CellX(grid.CellOf(_index));
			const int _cellY = grid.CellY(grid.CellOf(_index));

			for (int _y = max(_cellY - _cellReach, 0); _y <= min(_cellY + _cellReach, grid.GetRowCount() - 1); ++_y)
			{
				for (int _x = max(_cellX - _cellReach, 0); _x <= min(_cellX + _cellReach, grid.GetColumnCount() - 1); ++_x)
				{
					const int _cell = grid.CellAt(_x, _y);
					for (int _slot = grid.CellBegin(_cell); _slot < grid.CellEnd(_cell); ++_slot)
					{
						const int _other = grid.ItemAt(_slot);
						if (_other == _index || particles[_other].material != Material::Goo)
						{
							continue;
						}

						const sf::Vector2f _delta = particles[_other].position - particles[_index].position;
						const float _distanceSquared = _delta.x * _delta.x + _delta.y * _delta.y;
						if (_distanceSquared < _reachSquared && _distanceSquared > _minDistanceSquared)
						{
							const float _distance = sqrt(_distanceSquared);
							_sum += _delta / _distance * (settings.gooStrength * (_distance - _minDistance));
						}
					}
				}
			}
		}
		corrections[_index] = _sum; // Écrit aussi (0, 0) pour le sable : le tampon est réutilisé
	}
}

void ParticleSimulation::KeepInWorld(Particle& _particle) const
{
	_particle.position.x = clamp(_particle.position.x, _radius, settings.worldWidth - _radius);
	_particle.position.y = clamp(_particle.position.y, _radius, settings.worldHeight - _radius);
}

uint64_t ParticleSimulation::GetChecksum() const
{
	/* FNV-1a sur les octets des particules : le moindre bit différent change l'empreinte */
	uint64_t _hash = 1469598103934665603ull;
	const unsigned char* _bytes = reinterpret_cast<const unsigned char*>(particles.data());
	for (size_t _index = 0; _index < particles.size() * sizeof(Particle); ++_index)
	{
		_hash = (_hash ^ _bytes[_index]) * 1099511628211ull;
	}
	return _hash;
}