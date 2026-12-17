#include "Simulation/ParticleSimulation.h"

#include <algorithm>
#include <cmath>

namespace
{
	constexpr float MAX_STEP_RADIUS_FRACTION = 0.3f;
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
	: settings(_settings), seed(_seed), stats(_settings.radius)
{
	grid.Configure(settings.worldWidth, settings.worldHeight, settings.radius * 2.0f);
	EnsurePool();
	particles.reserve(100'000);
	sortedParticles.reserve(100'000);
}

void ParticleSimulation::Reset(const int _count)
{
	noiseStep = 0;     // Même turbulence après chaque Reset : indispensable pour comparer mono et multi
	particles.clear();
	AddParticles(_count);
}

void ParticleSimulation::AddParticles(const int _count)
{
	/*
	* Les nouvelles particules apparaissent en haut, rangées en lignes sans se chevaucher entre elles.
	* Le premier quart de chaque ajout est de la glu, le reste du sable.
	*/
	const float _spacing = settings.radius * 2.0f + 0.5f;
	const float _origin = settings.radius + 0.5f;
	const int _columns = static_cast<int>((settings.worldWidth - settings.radius * 2.0f) / _spacing);
	const int _rows = static_cast<int>(settings.worldHeight / _spacing);
	const int _gooCount = static_cast<int>(_count * settings.gooFraction);

	const int _first = static_cast<int>(particles.size());
	particles.resize(_first + _count); // Taille fixée AVANT le multi : pas de réallocation pendant que les threads écrivent

	pool->ParallelFor(_count, BATCH_SIZE, [&](const int _batch, const int _begin, const int _end) {
		/* Générateur et distributions locaux au lot : leur état change à chaque tirage */
		minstd_rand _random(MixSeed(seed, static_cast<uint32_t>(_first), static_cast<uint32_t>(_batch)));
		uniform_real_distribution<float> _jitter(-0.2f, 0.2f);
		uniform_real_distribution<float> _speed(-0.5f, 0.5f);

		/* Colonne et ligne calculées une fois par lot, puis incrémentées */
		int _column = _begin % _columns;
		int _row = (_begin / _columns) % _rows;

		for (int _index = _begin; _index < _end; ++_index)
		{
			Particle& _particle = particles[_first + _index];
			_particle.position = { _origin + _column * _spacing + _jitter(_random), _origin + _row * _spacing + _jitter(_random) };
			_particle.previousPosition = _particle.position - sf::Vector2f{ _speed(_random), _speed(_random) };
			_particle.material = _index < _gooCount ? Material::Goo : Material::Sand;

			if (++_column == _columns)
			{
				_column = 0;
				if (++_row == _rows)
				{
					_row = 0;
				}
			}
		}
		});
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

	{
		StageScope _scope(_profile, "Tri");
		SortParticlesByCell();
	}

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
			StageScope _scope(_profile, "Cohesion");
			ApplyCohesion();
		}
		{
			StageScope _scope(_profile, "Collisions");
			SolveCollisions();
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

	const float _maxStep = settings.radius * MAX_STEP_RADIUS_FRACTION;
	const float _maxStepSquared = _maxStep * _maxStep;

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

		const float _stepSquared = _velocity.x * _velocity.x + _velocity.y * _velocity.y;
		if (_stepSquared > _maxStepSquared)
		{
			_velocity *= _maxStep / sqrt(_stepSquared);
		}
		_particle.previousPosition = _particle.position;
		_particle.position += _velocity + _acceleration * (_subDeltaTime * _subDeltaTime);
	}
}

/* ------------------------------------------------------------
* Grille (construite par le pool : voir ParticleGrid.h)
* ------------------------------------------------------------ */

void ParticleSimulation::BuildGrid()
{
	grid.Build(*pool, static_cast<int>(particles.size()), [this](const int _index) { return particles[_index].position; }, BATCH_SIZE);
}

/*
* OPTI : une fois par frame, on réécrit le tableau des particules dans l'ordre des cellules de la grille.
* Des particules voisines à l'écran deviennent voisines en mémoire : le cache du processeur sert bien plus souvent.
*/
void ParticleSimulation::SortParticlesByCell()
{
	BuildGrid();
	vector<Particle> _sorted(particles.size());
	for (size_t _slot = 0; _slot < particles.size(); ++_slot)
	{
		_sorted[_slot] = particles[grid.ItemAt(static_cast<int>(_slot))];
	}
	particles.swap(_sorted);
}

/* ------------------------------------------------------------
* Collisions
*
* MÊME algorithme qu'en mono : chaque paire est résolue tout de suite, dans les DEUX particules.
* Pour éviter les data races, on parcourt la grille par LIGNES de cellules :
* une particule n'écrit que dans les cellules voisines (1 cellule autour), donc deux lignes séparées
* de 3 lignes n'ont aucune particule en commun. On fait 3 passes (lignes 0,3,6... puis 1,4,7... puis 2,5,8...)
* et, dans une passe, les lignes sont réparties entre les threads.
* L'ordre de traitement ne dépend PAS du nombre de threads : résultat identique en mono et en multi.
* ------------------------------------------------------------ */

void ParticleSimulation::SolveCollisions()
{
	const int _rowCount = grid.GetRowCount();
	const int _particleCount = static_cast<int>(particles.size());
	constexpr int _stride = 3; // Portée 1 cellule => 2 * 1 + 1

	for (int _color = 0; _color < _stride; ++_color)
	{
		const int _bandCount = (_rowCount - _color + _stride - 1) / _stride;
		if (_bandCount <= 0)
		{
			continue;
		}

		batchStats.assign(_bandCount, ContactStats::Batch()); // OPTI : un petit compteur par ligne, plus de tableau de chevauchements

		/* Un lot = une ligne de cellules ; les lignes d'une même passe sont indépendantes */
		pool->ParallelFor(_bandCount, 1, [&](const int _batch, const int _begin, const int _end) {
			for (int _band = _begin; _band < _end; ++_band)
			{
				const int _row = _color + _band * _stride;
				SolveCollisionsRow(_row, batchStats[_band]);
			}
			});

		/* Fusion : une somme et un maximum ne dépendent pas de l'ordre, et on ne prend le verrou qu'une fois par ligne */
		for (const ContactStats::Batch& _lineStats : batchStats)
		{
			stats.Merge(_lineStats);
		}
	}

	pool->ParallelFor(_particleCount, BATCH_SIZE, [&](const int, const int _begin, const int _end) {
		for (int _index = _begin; _index < _end; ++_index)
		{
			KeepInWorld(particles[_index]);
		}
		});
}

void ParticleSimulation::SolveCollisionsRow(const int _cellY, ContactStats::Batch& _batch)
{
	const int _columnCount = grid.GetColumnCount();
	const int _firstRow = max(_cellY - 1, 0);
	const int _lastRow = min(_cellY + 1, grid.GetRowCount() - 1);

	for (int _cellX = 0; _cellX < _columnCount; ++_cellX)
	{
		const int _ownCell = grid.CellAt(_cellX, _cellY);
		const int _firstColumn = max(_cellX - 1, 0);
		const int _lastColumn = min(_cellX + 1, _columnCount - 1);

		for (int _ownSlot = grid.CellBegin(_ownCell); _ownSlot < grid.CellEnd(_ownCell); ++_ownSlot)
		{
			const int _index = grid.ItemAt(_ownSlot);

			/* OPTI : les cellules d'une même ligne se suivent dans la grille : les 3 voisines forment UNE seule plage de cases */
			for (int _y = _firstRow; _y <= _lastRow; ++_y)
			{
				const int _firstSlot = grid.CellBegin(grid.CellAt(_firstColumn, _y));
				const int _lastSlot = grid.CellEnd(grid.CellAt(_lastColumn, _y));
				for (int _slot = _firstSlot; _slot < _lastSlot; ++_slot)
				{
					const int _other = grid.ItemAt(_slot);
					if (_other <= _index)
					{
						continue; // Chaque paire une seule fois
					}

					const sf::Vector2f _delta = particles[_index].position - particles[_other].position;
					const float _distanceSquared = _delta.x * _delta.x + _delta.y * _delta.y;
					if (_distanceSquared < _minDistanceSquared && _distanceSquared > 1e-6f)
					{
						/* Chacune recule de la moitié du chevauchement */
						const float _distance = sqrt(_distanceSquared);
						const float _overlap = _minDistance - _distance;
						const sf::Vector2f _push = _delta / _distance * (0.5f * _overlap);
						particles[_index].position += _push;
						particles[_other].position -= _push; // Sans risque : aucune autre ligne de la passe n'arrive ici
						stats.Record(_batch, _overlap);
					}
				}
			}
		}
	}
}

/* ------------------------------------------------------------
* Cohésion : même principe que les collisions, avec une portée de _cellReach cellules
* (donc des lignes séparées de 2 * _cellReach + 1 lignes)
* ------------------------------------------------------------ */

void ParticleSimulation::ApplyCohesion()
{
	const int _cellReach = static_cast<int>(ceil(_reach / grid.GetCellSize()));
	const int _stride = 2 * _cellReach + 1;
	const int _rowCount = grid.GetRowCount();

	for (int _color = 0; _color < _stride; ++_color)
	{
		const int _bandCount = (_rowCount - _color + _stride - 1) / _stride;
		if (_bandCount <= 0)
		{
			continue;
		}

		pool->ParallelFor(_bandCount, 1, [&](const int, const int _begin, const int _end) {
			for (int _band = _begin; _band < _end; ++_band)
			{
				ApplyCohesionRow(_color + _band * _stride, _cellReach);
			}
			});
	}
}

void ParticleSimulation::ApplyCohesionRow(const int _cellY, const int _cellReach)
{
	/*
	* La glu : deux grains de glu proches (mais pas en contact) s'attirent un peu.
	* La portée dépasse une cellule : on regarde _cellReach cellules de chaque côté.
	*/
	const int _columnCount = grid.GetColumnCount();
	const int _firstRow = max(_cellY - _cellReach, 0);
	const int _lastRow = min(_cellY + _cellReach, grid.GetRowCount() - 1);

	for (int _cellX = 0; _cellX < _columnCount; ++_cellX)
	{
		const int _ownCell = grid.CellAt(_cellX, _cellY);
		const int _firstColumn = max(_cellX - _cellReach, 0);
		const int _lastColumn = min(_cellX + _cellReach, _columnCount - 1);

		for (int _ownSlot = grid.CellBegin(_ownCell); _ownSlot < grid.CellEnd(_ownCell); ++_ownSlot)
		{
			const int _index = grid.ItemAt(_ownSlot);
			if (particles[_index].material != Material::Goo)
			{
				continue;
			}

			/* OPTI : une seule plage de cases par ligne de cellules, au lieu d'une boucle par cellule */
			for (int _y = _firstRow; _y <= _lastRow; ++_y)
			{
				const int _firstSlot = grid.CellBegin(grid.CellAt(_firstColumn, _y));
				const int _lastSlot = grid.CellEnd(grid.CellAt(_lastColumn, _y));
				for (int _slot = _firstSlot; _slot < _lastSlot; ++_slot)
				{
					const int _other = grid.ItemAt(_slot);
					if (_other <= _index || particles[_other].material != Material::Goo)
					{
						continue;
					}

					const sf::Vector2f _delta = particles[_other].position - particles[_index].position;
					const float _distanceSquared = _delta.x * _delta.x + _delta.y * _delta.y;
					if (_distanceSquared < _reachSquared && _distanceSquared > _minDistanceSquared)
					{
						const float _distance = sqrt(_distanceSquared);
						const sf::Vector2f _pull = _delta / _distance * (settings.gooStrength * (_distance - _minDistance));
						particles[_index].position += _pull;
						particles[_other].position -= _pull;
					}
				}
			}
		}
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