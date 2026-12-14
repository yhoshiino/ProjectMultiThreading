#pragma once

#include <SFML/System/Vector2.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>

#include "Common/ThreadPool.h"

using namespace std;

/*
* ============================================================
* GRILLE PARALLÈLE (même rangement que UniformGrid, construite par le pool)
* ============================================================
*
* Mêmes accesseurs que UniformGrid (CellAt, CellBegin, CellEnd, ItemAt...) : le reste du code ne change pas.
* Seul Build change : il prend le pool et se fait en 4 étapes.
*   1. Chaque lot calcule la cellule de ses particules et les compte (compteur atomique par cellule)
*   2. Somme cumulée des compteurs (séquentielle : une seule passe sur les cellules)
*   3. Chaque lot range ses particules dans leur cellule (la place vient d'un compteur atomique)
*   4. Chaque cellule remet ses particules dans l'ordre des index et remet son compteur à 0
*
* Les étapes 1 et 3 mettent les particules d'une cellule dans un ordre qui dépend des threads.
* L'étape 4 le corrige : le résultat est EXACTEMENT celui de UniformGrid (même ordre d'index dans chaque cellule),
* donc identique en mono et en multi, quel que soit le nombre de threads.
*/
class ParticleGrid
{
public:
	void Configure(const float _width, const float _height, const float _cellSize)
	{
		cellSize = _cellSize;
		cellsX = static_cast<int>(ceil(_width / cellSize));
		cellsY = static_cast<int>(ceil(_height / cellSize));
		const size_t _cellCount = static_cast<size_t>(cellsX) * cellsY;
		cellStart.assign(_cellCount + 1, 0);
		cellCounter = make_unique<atomic<int>[]>(_cellCount);
		for (size_t _cell = 0; _cell < _cellCount; ++_cell)
		{
			cellCounter[_cell].store(0, memory_order_relaxed);
		}
	}

	int CellIndex(const sf::Vector2f _position) const
	{
		const int _x = clamp(static_cast<int>(_position.x / cellSize), 0, cellsX - 1);
		const int _y = clamp(static_cast<int>(_position.y / cellSize), 0, cellsY - 1);
		return _y * cellsX + _x;
	}

	/* _batchSize : taille FIXE des lots de particules (la même que celle de la simulation) */
	template <class PositionOf>
	void Build(ThreadPool& _pool, const int _count, PositionOf _positionOf, const int _batchSize)
	{
		cellOfItem.resize(_count);
		sortedItems.resize(_count);
		const int _cellCount = cellsX * cellsY;

		/* 1. Cellule de chaque particule + comptage */
		_pool.ParallelFor(_count, _batchSize, [&](const int, const int _begin, const int _end) {
			for (int _index = _begin; _index < _end; ++_index)
			{
				const int _cell = CellIndex(_positionOf(_index));
				cellOfItem[_index] = _cell;
				cellCounter[_cell].fetch_add(1, memory_order_relaxed);
			}
			});

		/* 2. Somme cumulée. Les compteurs sont remis à 0 : ils servent ensuite de curseur d'écriture dans chaque cellule */
		for (int _cell = 0; _cell < _cellCount; ++_cell)
		{
			cellStart[_cell + 1] = cellStart[_cell] + cellCounter[_cell].load(memory_order_relaxed);
			cellCounter[_cell].store(0, memory_order_relaxed);
		}

		/* 3. Rangement : chaque particule prend la prochaine place libre de sa cellule */
		_pool.ParallelFor(_count, _batchSize, [&](const int, const int _begin, const int _end) {
			for (int _index = _begin; _index < _end; ++_index)
			{
				const int _cell = cellOfItem[_index];
				const int _slot = cellStart[_cell] + cellCounter[_cell].fetch_add(1, memory_order_relaxed);
				sortedItems[_slot] = _index;
			}
			});

		/* 4. Chaque cellule remet ses particules dans l'ordre des index (cellules petites : tri très court)
		* et remet son compteur à 0 pour le prochain Build */
		_pool.ParallelFor(_cellCount, CELL_BATCH_SIZE, [&](const int, const int _begin, const int _end) {
			for (int _cell = _begin; _cell < _end; ++_cell)
			{
				cellCounter[_cell].store(0, memory_order_relaxed);
				const int _first = cellStart[_cell];
				const int _last = cellStart[_cell + 1];
				if (_last - _first > 1)
				{
					sort(sortedItems.begin() + _first, sortedItems.begin() + _last);
				}
			}
			});
	}

	int CellOf(const int _item) const
	{
		return cellOfItem[_item];
	}

	int CellX(const int _cell) const
	{
		return _cell % cellsX;
	}

	int CellY(const int _cell) const
	{
		return _cell / cellsX;
	}

	int CellAt(const int _x, const int _y) const
	{
		return _y * cellsX + _x;
	}

	int GetColumnCount() const
	{
		return cellsX;
	}

	int GetRowCount() const
	{
		return cellsY;
	}

	float GetCellSize() const
	{
		return cellSize;
	}

	int CellBegin(const int _cell) const
	{
		return cellStart[_cell];
	}

	int CellEnd(const int _cell) const
	{
		return cellStart[_cell + 1];
	}

	int ItemAt(const int _slot) const
	{
		return sortedItems[_slot];
	}

private:
	static constexpr int CELL_BATCH_SIZE = 4096; // Cellules par lot à l'étape 4

	float cellSize = 1.0f;
	int cellsX = 0;
	int cellsY = 0;
	vector<int> cellOfItem;
	vector<int> cellStart;
	unique_ptr<atomic<int>[]> cellCounter; // Compteur puis curseur d'écriture, par cellule
	vector<int> sortedItems;
};