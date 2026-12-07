#pragma once

#include "GkSleeveVolumeKernel.hpp"

namespace GakuMotion::SleeveVolume
{
	inline Matrix Compose(const Matrix& left, const Matrix& right)
	{
		Matrix out{};
		for (size_t i = 0; i < 3; ++i)
		{
			for (size_t j = 0; j < 4; ++j)
			{
				out.m[4*i+j] = left.m[4*i]*right.m[j] + left.m[4*i+1]*right.m[4+j] +
					left.m[4*i+2]*right.m[8+j] + (j == 3 ? left.m[4*i+3] : 0.f);
			}
		}
		return out;
	}

	inline Vec3 Origin(const Matrix& transform)
	{
		return {transform.m[3], transform.m[7], transform.m[11]};
	}

	inline float Ease(float value)
	{
		const float t = std::clamp(value, 0.f, 1.f);
		return t*t*t*(10.f+t*(-15.f+6.f*t));
	}

	inline bool Axis(Vec3 start, Vec3 end, Vec3& unit)
	{
		const auto d = end-start;
		const float length = std::sqrt(Dot(d,d));
		if (!std::isfinite(length) || length < 1.e-6f) return false;
		unit = d*(1.f/length);
		return true;
	}

	inline Matrix AxisRotation(Vec3 pivot, Vec3 unit, float degrees)
	{
		const float radians = degrees * 0.01745329251994329577f;
		const float c = std::cos(radians), s = std::sin(radians), k = 1.f-c;
		const auto [x,y,z] = unit;
		Matrix result{{
			c+x*x*k, x*y*k-z*s, x*z*k+y*s, 0.f,
			x*y*k+z*s, c+y*y*k, y*z*k-x*s, 0.f,
			x*z*k-y*s, y*z*k+x*s, c+z*z*k, 0.f,
		}};
		const auto t = pivot-result.Apply(pivot);
		result.m[3]=t.x; result.m[7]=t.y; result.m[11]=t.z;
		return result;
	}

	inline std::array<float,3> Edge3Angles(float upper, float lower)
	{
		const float opposite = (std::max)(0.f, -std::copysign(1.f,upper)*lower) /
			(std::max)(1.f,std::abs(upper));
		const float gain = .22f*(1.f-.55f*Ease((opposite-.12f)/.31f))*
			Ease((std::abs(upper)-52.f)/27.f);
		const float u = std::clamp(upper,-145.f,145.f)*gain;
		return {u,std::clamp(lower,-145.f,145.f)*gain,-.66f*u};
	}

	// Unity continues using its original four-weight palette. Convert a desired
	// posed-space displacement into the private mesh's bind space.
	inline bool InverseSkinOffset(const Matrix& skin, Vec3 delta, Vec3& result)
	{
		const Vec3 a{skin.m[0],skin.m[4],skin.m[8]};
		const Vec3 b{skin.m[1],skin.m[5],skin.m[9]};
		const Vec3 c{skin.m[2],skin.m[6],skin.m[10]};
		const auto bc = Cross(b,c);
		const float determinant = Dot(a,bc);
		if (!std::isfinite(determinant) || std::abs(determinant)<1.e-5f) return false;
		result = {Dot(delta,bc)/determinant,Dot(delta,Cross(c,a))/determinant,Dot(delta,Cross(a,b))/determinant};
		return IsFinite(result);
	}
}
