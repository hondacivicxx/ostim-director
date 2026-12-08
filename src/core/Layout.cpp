#include "Layout.h"

#include <algorithm>
#include <cmath>

namespace dir
{
	namespace
	{
		constexpr std::uint32_t kGold = 0xE8CF8A;
		constexpr std::uint32_t kOn = 0x9FE08A;
		constexpr std::uint32_t kWhite = 0xFFFFFF;
		constexpr std::uint32_t kBlack = 0x000000;
		constexpr std::uint32_t kRed = 0xFF5A5A;
		constexpr std::uint32_t kAnim[2] = { 0xC9A75A, 0x8A9FC9 };

		struct Out
		{
			std::vector<Prim>& p;
			double dim{ 1 };  // alpha factor (busy list)

			void Rect(double x, double y, double w, double h, std::uint32_t fill, double fa, std::uint32_t stroke = 0, double sa = 0, double sw = 1)
			{
				Prim r;
				r.t = Prim::T::Rect;
				r.x = x, r.y = y, r.w = w, r.h = h;
				r.fill = fill, r.fillA = fa * dim, r.stroke = stroke, r.strokeA = sa * dim, r.strokeW = sw;
				p.push_back(std::move(r));
			}
			void Text(double x, double y, double w, const std::string& s, double size, std::uint32_t c, double a, int align = 0, double spacing = 0)
			{
				if (s.empty() || w <= 2) {
					return;
				}
				Prim r;
				r.t = Prim::T::Text;
				r.x = x, r.y = y, r.w = w, r.h = size * 1.35 + 2;
				r.text = s, r.size = size, r.fill = c, r.fillA = a * dim, r.align = align, r.spacing = spacing;
				p.push_back(std::move(r));
			}
			void Wrap(double x, double y, double w, double h, const std::string& s, double size, std::uint32_t c, double a)
			{
				if (s.empty()) {
					return;
				}
				Prim r;
				r.t = Prim::T::Text;
				r.x = x, r.y = y, r.w = w, r.h = h;
				r.text = s, r.size = size, r.fill = c, r.fillA = a * dim, r.wrap = true;
				p.push_back(std::move(r));
			}
			void Poly(std::vector<std::pair<double, double>> pts, std::uint32_t c, double a, bool fill, double sw = 1.5, bool closed = true)
			{
				Prim r;
				r.t = Prim::T::Poly;
				r.pts = std::move(pts);
				r.closed = closed;
				if (fill) {
					r.fill = c, r.fillA = a * dim;
				} else {
					r.stroke = c, r.strokeA = a * dim, r.strokeW = sw;
				}
				p.push_back(std::move(r));
			}
			void Circle(double cx, double cy, double rad, std::uint32_t fill, double fa, std::uint32_t stroke, double sa, double sw = 1)
			{
				Prim r;
				r.t = Prim::T::Circle;
				r.x = cx, r.y = cy, r.w = rad;
				r.fill = fill, r.fillA = fa * dim, r.stroke = stroke, r.strokeA = sa * dim, r.strokeW = sw;
				p.push_back(std::move(r));
			}

			// A vector icon in a box of size s centred at cx, cy.
			void Icon(dir::Icon k, double cx, double cy, double s, std::uint32_t c, double a)
			{
				const double u = s / 2;
				auto P = [&](double x, double y) { return std::pair<double, double>{ cx + x * u, cy + y * u }; };
				auto line = [&](double x0, double y0, double x1, double y1, double w = 1.5) { Poly({ P(x0, y0), P(x1, y1) }, c, a, false, w, false); };
				switch (k) {
				case dir::Icon::Play:
					Poly({ P(-0.4, -0.6), P(0.6, 0), P(-0.4, 0.6) }, c, a, true);
					break;
				case dir::Icon::Film:
					Poly({ P(-0.7, -0.5), P(0.7, -0.5), P(0.7, 0.5), P(-0.7, 0.5) }, c, a, false);
					line(-0.7, -0.25, 0.7, -0.25, 1);
					line(-0.7, 0.25, 0.7, 0.25, 1);
					line(-0.25, -0.5, -0.25, 0.5, 1);
					line(0.25, -0.5, 0.25, 0.5, 1);
					break;
				case dir::Icon::Plus:
					line(0, -0.6, 0, 0.6, 2);
					line(-0.6, 0, 0.6, 0, 2);
					break;
				case dir::Icon::New:
					Poly({ P(-0.55, -0.65), P(0.55, -0.65), P(0.55, 0.65), P(-0.55, 0.65) }, c, a, false);
					line(0, -0.35, 0, 0.35, 2);
					line(-0.35, 0, 0.35, 0, 2);
					break;
				case dir::Icon::Diamond:
					Poly({ P(0, -0.6), P(0.6, 0), P(0, 0.6), P(-0.6, 0) }, c, a, true);
					break;
				case dir::Icon::Pencil:
					line(-0.45, 0.45, 0.45, -0.45, 3);
					Poly({ P(-0.62, 0.62), P(-0.55, 0.3), P(-0.3, 0.55) }, c, a, true);
					break;
				case dir::Icon::Cross:
					line(-0.45, -0.45, 0.45, 0.45, 2);
					line(-0.45, 0.45, 0.45, -0.45, 2);
					break;
				case dir::Icon::Up:
					line(0, 0.6, 0, -0.3, 2);
					Poly({ P(0, -0.65), P(0.4, -0.15), P(-0.4, -0.15) }, c, a, true);
					break;
				case dir::Icon::Down:
					line(0, -0.6, 0, 0.3, 2);
					Poly({ P(0, 0.65), P(0.4, 0.15), P(-0.4, 0.15) }, c, a, true);
					break;
				case dir::Icon::Camera:
					Poly({ P(-0.65, -0.35), P(0.25, -0.35), P(0.25, 0.35), P(-0.65, 0.35) }, c, a, true);
					Poly({ P(0.25, 0), P(0.65, -0.32), P(0.65, 0.32) }, c, a, true);
					break;
				case dir::Icon::Snap:
					Poly({ P(-0.65, -0.4), P(0.65, -0.4), P(0.65, 0.5), P(-0.65, 0.5) }, c, a, false);
					Poly({ P(-0.3, -0.4), P(-0.15, -0.6), P(0.15, -0.6), P(0.3, -0.4) }, c, a, false);
					Circle(cx, cy + 0.05 * u, 0.25 * u, 0, 0, c, a, 1.5);
					break;
				case dir::Icon::Speed:
					for (const double y : { -0.4, 0.0, 0.4 }) {
						Poly({ P(-0.6, y), P(-0.3, y - 0.15), P(0, y), P(0.3, y - 0.15), P(0.6, y) }, c, a, false, 1.5, false);
					}
					break;
				case dir::Icon::Clock:
					Circle(cx, cy, 0.6 * u, 0, 0, c, a, 1.5);
					line(0, 0, 0, -0.4);
					line(0, 0, 0.3, 0.1);
					break;
				case dir::Icon::Physics:
					Circle(cx - 0.1 * u, cy - 0.1 * u, 0.4 * u, 0, 0, c, a, 1.5);
					line(0.18, 0.18, 0.6, 0.6, 2);
					break;
				case dir::Icon::Eye:
					Poly({ P(-0.7, 0), P(-0.35, -0.35), P(0.35, -0.35), P(0.7, 0), P(0.35, 0.35), P(-0.35, 0.35) }, c, a, false);
					Circle(cx, cy, 0.2 * u, c, a, 0, 0);
					break;
				case dir::Icon::Bolt:
					Poly({ P(0.15, -0.7), P(-0.4, 0.1), P(-0.02, 0.1), P(-0.15, 0.7), P(0.4, -0.1), P(0.02, -0.1) }, c, a, true);
					break;
				case dir::Icon::ToTop:
					line(-0.55, -0.6, 0.55, -0.6, 2);
					line(0, 0.6, 0, -0.2, 2);
					Poly({ P(0, -0.45), P(0.35, -0.05), P(-0.35, -0.05) }, c, a, true);
					break;
				case dir::Icon::Below:
					line(-0.55, 0.6, 0.55, 0.6, 2);
					line(0, -0.6, 0, 0.2, 2);
					Poly({ P(0, 0.45), P(0.35, 0.05), P(-0.35, 0.05) }, c, a, true);
					break;
				case dir::Icon::Move:
					line(-0.6, 0, 0.6, 0);
					line(0, -0.6, 0, 0.6);
					Poly({ P(0, -0.7), P(0.18, -0.45), P(-0.18, -0.45) }, c, a, true);
					Poly({ P(0, 0.7), P(0.18, 0.45), P(-0.18, 0.45) }, c, a, true);
					Poly({ P(-0.7, 0), P(-0.45, 0.18), P(-0.45, -0.18) }, c, a, true);
					Poly({ P(0.7, 0), P(0.45, 0.18), P(0.45, -0.18) }, c, a, true);
					break;
				case dir::Icon::None:
					break;
				}
			}
			void Chevron(double cx, double cy, double s, std::uint32_t c, double a)
			{
				Poly({ { cx - s * 0.2, cy - s * 0.4 }, { cx + s * 0.2, cy }, { cx - s * 0.2, cy + s * 0.4 } }, c, a, false, 2, false);
			}
			void Tri(double cx, double cy, double s, int dir, std::uint32_t c, double a)
			{
				Poly({ { cx - dir * s * 0.35, cy - s * 0.45 }, { cx + dir * s * 0.4, cy }, { cx - dir * s * 0.35, cy + s * 0.45 } }, c, a, true);
			}
			void Check(double cx, double cy, double s, std::uint32_t c, double a)
			{
				Poly({ { cx - s * 0.3, cy }, { cx - s * 0.07, cy + s * 0.25 }, { cx + s * 0.32, cy - s * 0.28 } }, c, a, false, 2, false);
			}
			// ◀ value ▶, right-aligned at xr. Returns its left edge. textW: the value's text width; long values widen the box.
			double Value(double xr, double cy, const std::string& val, bool arrows, bool sel, double textW = 0)
			{
				const double vw = std::max(64.0, textW + 12);
				double x = xr;
				if (arrows) {
					x -= 20;
					Rect(x, cy - 10, 20, 20, kBlack, 0.5, kWhite, sel ? 0.6 : 0.3);
					Tri(x + 10, cy, 9, 1, kWhite, sel ? 1 : 0.6);
				}
				x -= vw;
				Text(x, cy - 10, vw, val, 14, kGold, 1, 1);
				if (arrows) {
					x -= 20;
					Rect(x, cy - 10, 20, 20, kBlack, 0.5, kWhite, sel ? 0.6 : 0.3);
					Tri(x + 10, cy, 9, -1, kWhite, sel ? 1 : 0.6);
				}
				return x;
			}
		};

		double RowHeight(const View::VRow& r)
		{
			switch (r.kind) {
			case Row::Kind::Sep: return 9;
			case Row::Kind::Info: return r.big ? 40 : 22;
			case Row::Kind::Head: return 32;
			default: return 42;
			}
		}
	}

	std::vector<Prim> Layout::Build(const View& v, const LayoutOptions& o)
	{
		std::vector<Prim> prims;
		Out out{ prims };
		const double W = o.width, H = o.height;
		auto tw = [&](const std::string& s, double size) {
			// UTF-8 aware character count
			double n = 0;
			for (const unsigned char ch : s) {
				n += (ch & 0xC0) != 0x80 ? 1 : 0;
			}
			return n * size * o.charWidth;
		};

		// ---------- Director window ----------
		if (v.window) {
			const double ww = std::min(470.0, W - 32);
			const double x0 = W - 16 - ww, y0 = 16, wh = H - 16 - 82;
			out.Rect(x0, y0, ww, wh, kBlack, 0.75, v.menuFocus ? kGold : kWhite, v.menuFocus ? 0.8 : 0.25);
			const double ix = x0 + 14, iw = ww - 28;
			double y = y0 + 12;

			// title
			out.Text(ix, y, 200, "DIRECTOR", 13, kGold, 1, 0, 4);
			out.Text(ix + iw - 160, y + 1, 160, v.playing ? "" : "Start: close", 11, kWhite, 0.45, 2);
			y += 20;

			// path
			std::string crumb;
			for (std::size_t i = 0; i < v.crumb.size(); ++i) {
				crumb += (i ? "  \xE2\x80\xBA  " : "") + v.crumb[i];
			}
			out.Text(ix, y + 2, iw, crumb, 12, kWhite, 0.7);
			y += 23;

			// back button
			if (!v.back.empty()) {
				const std::string keys = v.backKeys;
				const double bw = 14 + 12 + 8 + tw(v.back, 14) + 10 + tw(keys, 11) + 14;
				out.Rect(ix, y, std::min(bw, iw), 30, kBlack, 0.5, kGold, 1);
				if (v.backIsCancel) {
					out.Icon(Icon::Cross, ix + 20, y + 15, 12, kGold, 1);
				} else {
					out.Tri(ix + 20, y + 15, 11, -1, kGold, 1);
				}
				out.Text(ix + 34, y + 6, tw(v.back, 14) + 8, v.back, 14, kGold, 1);
				out.Text(ix + 34 + tw(v.back, 14) + 12, y + 8, tw(keys, 11) + 10, keys, 11, kWhite, 0.45);
				y += 38;
			}
			// same-kind bar
			if (!v.prevName.empty() || !v.nextName.empty()) {
				const double half = iw / 2;
				if (!v.prevName.empty()) {
					out.Text(ix, y, 26, "LB", 11, kWhite, 0.45);
					out.Tri(ix + 26, y + 8, 9, -1, kWhite, 0.7);
					out.Text(ix + 34, y, half - 40, v.prevName, 12, kWhite, 0.75);
				}
				if (!v.nextName.empty()) {
					out.Text(ix + half, y, half - 40, v.nextName, 12, kWhite, 0.75, 2);
					out.Tri(ix + iw - 32, y + 8, 9, 1, kWhite, 0.7);
					out.Text(ix + iw - 24, y, 24, "RB", 11, kWhite, 0.45, 2);
				}
				y += 22;
			}

			// playing bar
			if (v.playing) {
				out.Rect(ix, y, iw, 30, kBlack, 0.3, kGold, 1);
				out.Text(ix + 8, y + 7, 80, v.paused ? "PAUSED" : "PLAYING", 12, kGold, 1, 0, 2);
				const double dotsW = v.nSpeeds * 12.0;
				const double timeW = 80;
				out.Text(ix + 88, y + 7, iw - 88 - dotsW - timeW - 70, v.playLabel + " \xC2\xB7 " + v.playCam, 12, kWhite, 1);
				const double sx = ix + iw - timeW - dotsW - 8;
				out.Text(sx - 46, y + 7, 46, "speed", 12, kWhite, 0.7, 2);
				for (int i = 0; i < v.nSpeeds; ++i) {
					out.Circle(sx + 8 + i * 12, y + 15, 4.5, kWhite, i <= v.speed ? 1 : 0, kWhite, 1);
				}
				out.Text(ix + iw - timeW - 4, y + 7, timeW, v.playTime, 12, kWhite, 0.85, 2);
				y += 38;
			}

			// list
			const double listTop = y;
			const double listBottom = y0 + wh - 12 - 17 - 50;
			const double listH = listBottom - listTop;
			std::string key;
			for (const auto& c : v.crumb) {
				key += c + "|";
			}
			if (key != _pageKey) {
				_pageKey = key;
				_scroll = 0;
			}
			std::vector<double> top(v.rows.size());
			double total = 0;
			for (std::size_t i = 0; i < v.rows.size(); ++i) {
				top[i] = total;
				total += RowHeight(v.rows[i]);
			}
			if (v.sel >= 0 && v.sel < static_cast<int>(v.rows.size())) {
				const double st = top[static_cast<std::size_t>(v.sel)], sb = st + RowHeight(v.rows[static_cast<std::size_t>(v.sel)]);
				// show the section heading above the first row of a section too
				double want = st;
				if (v.sel > 0 && v.rows[static_cast<std::size_t>(v.sel - 1)].kind == Row::Kind::Head) {
					want = top[static_cast<std::size_t>(v.sel - 1)];
				}
				if (want < _scroll) {
					_scroll = want;
				}
				if (sb > _scroll + listH) {
					_scroll = sb - listH;
				}
			}
			_scroll = std::clamp(_scroll, 0.0, std::max(0.0, total - listH));
			if (total > listH) {
				const double bh = listH * listH / total;
				const double by = listTop + (listH - bh) * (_scroll / (total - listH));
				out.Rect(x0 + ww - 6, by, 3, bh, kWhite, 0.3);
			}
			out.dim = v.busy ? 0.45 : 1;
			for (std::size_t i = 0; i < v.rows.size(); ++i) {
				const auto& r = v.rows[i];
				const double ry = listTop + top[i] - _scroll;
				const double rh = RowHeight(r);
				if (ry < listTop - 0.5 || ry + rh > listBottom + 0.5) {
					continue;
				}
				switch (r.kind) {
				case Row::Kind::Sep:
					out.Rect(ix, ry + 4, iw, 1, kWhite, 0.12);
					continue;
				case Row::Kind::Info:
					if (r.big) {
						out.Rect(ix, ry + 2, iw, rh - 4, kBlack, 0.5, kGold, 0.6);
						out.Text(ix + 10, ry + 8, iw - 20, r.label, 18, kWhite, 1);
					} else {
						out.Text(ix + 6, ry + 3, iw - 12, r.label, 12, kWhite, 0.55);
					}
					continue;
				case Row::Kind::Head:
					out.Text(ix + 6, ry + 11, iw - 12, r.label, 11, kGold, 1, 0, 3);
					out.Rect(ix, ry + 29, iw, 1, kGold, 0.25);
					continue;
				default:
					break;
				}
				const bool sel = r.sel && v.menuFocus;
				if (!r.keys.empty()) {
					// on-screen keyboard: one box per key across the row
					const double gap = 4, n = static_cast<double>(r.keys.size());
					const double kw = (iw - gap * (n - 1)) / n;
					for (std::size_t k = 0; k < r.keys.size(); ++k) {
						const double kx = ix + static_cast<double>(k) * (kw + gap);
						const bool on = sel && static_cast<int>(k) == r.keySel;
						out.Rect(kx, ry + 3, kw, rh - 6, on ? kGold : kBlack, on ? 0.9 : 0.5, on ? kGold : kWhite, on ? 1 : (r.sel ? 0.6 : 0.3));
						const double fs = r.keys[k].size() > 1 ? 12 : 16;
						out.Text(kx, ry + rh / 2 - fs * 0.62, kw, r.keys[k], fs, on ? kBlack : kWhite, 1, 1);
					}
					continue;
				}
				if (r.sel) {
					out.Rect(ix, ry, iw, rh, kWhite, sel ? 0.08 : 0.03, kWhite, sel ? 0.6 : 0.25);
				}
				const double tx = ix + 6, ty = ry + 5, cy = ry + rh / 2;
				const double la = r.off ? 0.45 : 1;
				if (r.kind == Row::Kind::Check) {
					out.Rect(tx, ty, 32, 32, kBlack, 0.4, r.checked ? kOn : kWhite, r.checked ? 1 : 0.7);
					if (r.checked) {
						out.Check(tx + 16, ty + 16, 20, kOn, 1);
					}
				} else {
					const auto c = r.play ? kGold : kWhite;
					out.Rect(tx, ty, 32, 32, kBlack, 0.55, r.play ? kGold : kWhite, sel ? 1 : 0.8, sel ? 1.5 : 1);
					out.Icon(r.icon, tx + 16, ty + 16, 18, c, 1);
				}
				double right = ix + iw - 6;
				if (r.opens) {
					out.Chevron(right - 8, cy, 18, kWhite, 0.6);
					right -= 24;
				}
				const double lx = tx + 42;
				if (r.kind == Row::Kind::Change) {
					// "Cam 2 starts, at ◀ 4.0 s ▶  speed 3"
					out.Text(right - 60, cy - 10, 60, r.speed, 14, kGold, 1, 1);
					out.Text(right - 60 - 44, cy - 8, 44, "speed", 11, kWhite, 0.55, 2);
					const double vx = out.Value(right - 112, cy, r.at, true, sel);
					out.Text(vx - 26, cy - 8, 20, "at", 11, kWhite, 0.55, 2);
					out.Text(lx, cy - 8, vx - 24 - lx, r.pre, 11, kWhite, 0.55);
					continue;
				}
				if (!r.val.empty()) {
					right = out.Value(right, cy, r.val, r.hasLR, sel, tw(r.val, 14)) - 8;
				}
				const auto lc = r.danger ? kRed : kWhite;
				if (r.sub.empty()) {
					out.Text(lx, cy - 10, right - lx, r.label, 14, lc, la);
				} else {
					out.Text(lx, ry + 4, right - lx, r.label, 14, lc, la);
					out.Text(lx, ry + 22, right - lx, r.sub, 11, kWhite, 0.55 * la);
				}
			}
			out.dim = 1;

			// description and hint line
			const double dy = listBottom + 8;
			out.Rect(ix, dy, iw, 1, kWhite, 0.15);
			out.Wrap(ix, dy + 5, iw, 36, v.desc, 12, kWhite, 0.75);
			out.Text(ix, y0 + wh - 12 - 15, iw, v.hint, 11, kWhite, 0.55);
		}

		// ---------- toast ----------
		if (!v.toast.empty()) {
			const double w = std::min(W * 0.9, tw(v.toast, 13) + 36);
			out.Rect(W / 2 - w / 2, H - 92 - 36, w, 36, kBlack, 0.9, kGold, 1);
			out.Text(W / 2 - w / 2 + 8, H - 92 - 36 + 9, w - 16, v.toast, 13, kWhite, 1, 1);
		}

		// ---------- strip ----------
		if (v.strip) {
			const double sw = std::min(620.0, W - 24 - 20);
			const double bx = W / 2 - sw / 2 - 10, by = H - 10 - 52;
			out.Rect(bx, by, sw + 20, 52, kBlack, 0.6, v.stripFocus ? kGold : kWhite, v.stripFocus ? 1 : 0.2);
			const double ix = bx + 10, iy = by + 6;
			const double T = std::max(v.total, 1e-6);
			auto X = [&](double t) { return ix + t / T * sw; };
			out.Text(ix + sw / 2, by - 17, sw / 2, v.stripTitle, 11, kWhite, 0.6, 2);
			if (v.stripFocus) {
				out.Text(ix, by - 17, sw * 0.62, v.stripLevel, 11, kGold, 1);
			}
			double animNameEnd = -1e9;
			auto names = v.names;
			std::ranges::stable_sort(names, [](const auto& a, const auto& b) { return a.start < b.start - 1e-9 || (std::abs(a.start - b.start) < 1e-9 && a.anim && !b.anim); });
			for (const auto& n : names) {
				const double w = (n.end - n.start) / T * sw - (n.anim ? 4 : 2);
				if (n.anim) {
					animNameEnd = X(n.start) + std::min(w, tw(n.text, 11) + 6);
				} else if (w <= 22 || X(n.start) < animNameEnd) {
					continue;  // too small, or over the animation's name
				}
				out.Text(X(n.start) + 2, iy + 4, w, n.text, 11, n.anim ? kGold : kWhite, n.anim ? 1 : 0.45);
			}
			out.Rect(ix, iy + 22, sw, 12, kWhite, 0.06);
			for (const auto& s : v.segs) {
				out.Rect(X(s.start), iy + 22, std::max(1.0, X(s.end) - X(s.start) - 1), 12, kAnim[s.color], s.hi ? 1 : 0.35);
			}
			for (const double c : v.cuts) {
				out.Rect(X(c), iy + 22, 1, 12, kBlack, 0.9);
			}
			for (const auto& s : v.speeds) {
				const double h = 2 + s.frac * 6;
				out.Rect(X(s.start), iy + 44 - h, std::max(0.5, X(s.end) - X(s.start)), h, kOn, 0.55);
			}
			if (v.stripFocus) {
				for (const double m : v.markers) {
					out.Rect(X(m) - 1, iy + 35, 2, 9, kWhite, 0.9);
				}
			}
			if (v.selSpan.second >= v.selSpan.first) {
				const double sx = X(v.selSpan.first);
				const double w = std::max(3.0, X(v.selSpan.second) - sx);
				const double top = v.selPoint ? iy + 19 : iy + 19;
				const double hh = v.selPoint ? 27 : 18;
				out.Rect(v.selPoint ? sx - 2 : sx, top, v.selPoint ? 4 : w, hh, 0, 0, kWhite, 1, v.stripFocus ? 2 : 1);
			}
			if (v.head >= 0) {
				out.Rect(X(v.head) - 1, iy + 17, 2, 30, kRed, 1);
			}
		}
		return prims;
	}
}
