#pragma once

#include <array>
#include <cstdint>
#include <mutex>
#include <string>

using namespace std;

/* OPTI : des contacts comptés localement, sans verrou, puis ajoutés en une seule fois */
struct ContactBatch
{
	int64_t contacts = 0;
	float worstOverlap = 0.0f;
	array<int64_t, 8> histogram{};
};

/*
* Statistiques de contact affichées dans le HUD : nombre de contacts, pire chevauchement, histogramme.
* Multithread : chaque lot (une ligne de cellules) remplit SON Batch sans aucun verrou,
* puis le thread principal fusionne les lots dans l'ordre avec Merge.
*/
class ContactStats
{
public:
	/* Stats d'UN lot : un seul thread l'écrit, donc pas de verrou. alignas(64) évite le false sharing entre lots voisins */
	struct alignas(64) Batch
	{
		int64_t contacts = 0;
		float worstOverlap = 0.0f;
		array<int64_t, 8> histogram{}; // Chevauchement en huitièmes de rayon
	};

	explicit ContactStats(const float _radius);

	void Record(const float _overlap);
	void Count(ContactBatch& _batch, const float _overlap) const; // Sans verrou : chacun son ContactBatch
	void Merge(const ContactBatch& _batch);                       // Un seul verrou pour tout le lot
	void Record(Batch& _batch, const float _overlap) const; // Sans verrou : ne touche que le lot
	void Merge(const Batch& _batch);                         // Thread principal, une fois par lot
	void Reset();
	string GetLine() const;

private:
	mutable mutex statsMutex;
	float radius = 1.0f;
	int64_t contacts = 0;
	float worstOverlap = 0.0f;
	array<int64_t, 8> histogram{}; // Chevauchement en huitièmes de rayon
};