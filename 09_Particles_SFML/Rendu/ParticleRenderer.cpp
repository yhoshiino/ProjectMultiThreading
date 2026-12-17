#include "Rendu/ParticleRenderer.h"

#include <algorithm>
#include <cmath>

void ParticleRenderer::BuildVertices(const ParticleSimulation& _simulation, sf::VertexArray& _vertices, FrameProfile& _profile) const
{
	StageScope _scope(_profile, "Sommets");

	const vector<Particle>& _particles = _simulation.GetParticles();
	const float _radius = _simulation.GetSettings().radius;
	const float _subDeltaTime = _simulation.GetLastSubDeltaTime();

	_vertices.setPrimitiveType(sf::PrimitiveType::Triangles);
	_vertices.resize(_particles.size() * 6);


	_simulation.GetPool().ParallelFor(static_cast<int>(_particles.size()), 1024, [&](const int, const int _begin, const int _end) {
		for (int _index = _begin; _index < _end; ++_index)
		{
			const Particle& _particle = _particles[_index];
			const sf::Vector2f _velocity = (_particle.position - _particle.previousPosition) / _subDeltaTime;
			const float _speed = sqrt(_velocity.x * _velocity.x + _velocity.y * _velocity.y);
			const sf::Color _color = SpeedColor(_speed, _particle.material);

			/* Chaque particule a SES 6 sommets : aucun conflit entre threads */
			sf::Vertex* _quad = &_vertices[_index * 6];

			const float _left = _particle.position.x - _radius;
			const float _right = _particle.position.x + _radius;
			const float _top = _particle.position.y - _radius;
			const float _bottom = _particle.position.y + _radius;
			_quad[0] = sf::Vertex{ { _left, _top }, _color };
			_quad[1] = sf::Vertex{ { _right, _top }, _color };
			_quad[2] = sf::Vertex{ { _right, _bottom }, _color };
			_quad[3] = sf::Vertex{ { _left, _top }, _color };
			_quad[4] = sf::Vertex{ { _right, _bottom }, _color };
			_quad[5] = sf::Vertex{ { _left, _bottom }, _color };
		}
		});
}

sf::Color ParticleRenderer::SpeedColor(const float _speed, const Material _material) const
{
	const int _key = static_cast<int>(_speed * 0.5f) * 2 + static_cast<int>(_material);


	const float _t = min(_speed / 500.0f, 1.0f);
	const sf::Color _color = _material == Material::Goo
		? sf::Color(static_cast<uint8_t>(80 + 175 * _t), static_cast<uint8_t>(200 - 70 * _t), static_cast<uint8_t>(110 - 50 * _t))
		: sf::Color(static_cast<uint8_t>(60 + 195 * _t), static_cast<uint8_t>(150 - 20 * _t), static_cast<uint8_t>(255 - 195 * _t));
	return _color;
}
