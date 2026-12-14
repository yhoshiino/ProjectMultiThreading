#include "Simulation/ContactStats.h"

#include <algorithm>
#include <cstdio>

ContactStats::ContactStats(const float _radius)
	: radius(_radius)
{
}

void ContactStats::Record(Batch& _batch, const float _overlap) const
{
	++_batch.contacts;
	_batch.worstOverlap = max(_batch.worstOverlap, _overlap);
	const int _bucket = min(static_cast<int>(_overlap / radius * 8.0f), static_cast<int>(_batch.histogram.size()) - 1);
	++_batch.histogram[_bucket];
}

void ContactStats::Merge(const Batch& _batch)
{
	/* Compteurs entiers et max : le résultat ne dépend pas de l'ordre de fusion */
	lock_guard<mutex> _guard(statsMutex);
	contacts += _batch.contacts;
	worstOverlap = max(worstOverlap, _batch.worstOverlap);
	for (size_t _index = 0; _index < histogram.size(); ++_index)
	{
		histogram[_index] += _batch.histogram[_index];
	}
}

void ContactStats::Count(ContactBatch& _batch, const float _overlap) const
{
	++_batch.contacts;
	_batch.worstOverlap = max(_batch.worstOverlap, _overlap);
	const int _bucket = min(static_cast<int>(_overlap / radius * 8.0f), static_cast<int>(_batch.histogram.size()) - 1);
	++_batch.histogram[_bucket];
}

void ContactStats::Merge(const ContactBatch& _batch)
{
	lock_guard<mutex> _guard(statsMutex);
	contacts += _batch.contacts;
	worstOverlap = max(worstOverlap, _batch.worstOverlap);
	for (size_t _index = 0; _index < histogram.size(); ++_index)
	{
		histogram[_index] += _batch.histogram[_index];
	}
}

void ContactStats::Reset()
{
	lock_guard<mutex> _guard(statsMutex);
	contacts = 0;
	worstOverlap = 0.0f;
	histogram.fill(0);
}

string ContactStats::GetLine() const
{
	lock_guard<mutex> _guard(statsMutex);
	const int64_t _deep = histogram[4] + histogram[5] + histogram[6] + histogram[7];
	const double _deepPercent = contacts > 0 ? 100.0 * _deep / contacts : 0.0;
	char _buffer[160];
	snprintf(_buffer, sizeof(_buffer), "Contacts/frame : %lld   pire chevauchement : %.2f px   profonds : %.1f %%",
		static_cast<long long>(contacts), worstOverlap, _deepPercent);
	return _buffer;
}