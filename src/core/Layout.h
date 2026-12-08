#pragma once
// Turns a View into simple draw items (boxes, lines, text) in stage pixels.
// The plugin draws them with Scaleform; the tests draw them as SVG to check the layout.

#include "Director.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace dir
{
	struct Prim
	{
		enum class T { Rect, Text, Poly, Circle } t{ T::Rect };
		double x{ 0 }, y{ 0 }, w{ 0 }, h{ 0 };   // Circle: x, y = centre, w = radius
		std::uint32_t fill{ 0 };
		double fillA{ 0 };                         // 0 = no fill. Text: its colour.
		std::uint32_t stroke{ 0 };
		double strokeA{ 0 };                       // 0 = no outline
		double strokeW{ 1 };
		std::string text;
		double size{ 12 };
		int align{ 0 };  // 0 left, 1 centre, 2 right
		double spacing{ 0 };
		bool wrap{ false };
		std::vector<std::pair<double, double>> pts;
		bool closed{ true };
	};

	struct LayoutOptions
	{
		double width{ 1920 };   // stage size in layout pixels (the stage divided by the scale)
		double height{ 1080 };
		double charWidth{ 0.52 };  // guessed text width per character, times the font size
	};

	class Layout
	{
	public:
		std::vector<Prim> Build(const View& v, const LayoutOptions& o);

	private:
		double _scroll{ 0 };
		std::string _pageKey;
	};
}
