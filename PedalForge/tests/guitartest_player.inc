    // ---- the player (included into main)
    {
        using perc3d::Guitarist;
        using perc3d::V3;
        auto finite = [] (const perc3d::Mesh& m) { for (const auto& p : m.pos) if (! std::isfinite (p.x + p.y + p.z)) return false; return true; };
        auto settle = [] (Guitarist& g, double& t, double until) { for (; t < until; t += 1.0 / 60.0) g.update (t); };
        // fingertips on the strings they press, for open, barre and power shapes and a solo note
        struct Case { const char* name; fingering::Fingering f; };
        const Case cases[] {
            { "C", forChord (0, pcsOf ({ 0, 4, 7 }), 48) }, { "G", forChord (7, pcsOf ({ 7, 11, 2 }), 43) },
            { "F barre", forChord (5, pcsOf ({ 5, 9, 0 }), 41) }, { "Bm barre", forChord (11, pcsOf ({ 11, 2, 6 }), 47) },
            { "D7", forChord (2, pcsOf ({ 2, 6, 9, 0 }), 50) }, { "G5 at 3", forChord (7, pcsOf ({ 7, 2 }), 43) },
            { "solo A at 7 (D string)", forNote (57, 5, 2) }, { "solo C at 13", forNote (72, 12, 4) },
        };
        Guitarist g;
        double t = 0.0;
        float worst = 0.0f;
        std::string detail;
        bool ok = true;
        for (const auto& c : cases)
        {
            g.fret (c.f, t, false);
            settle (g, t, t + 0.3);
            for (int i = 0; i < 4; ++i)
            {
                V3 target;
                if (! g.fingerTarget (i, target)) continue;
                const float miss = perc3d::len (g.fingertip (i) - target) * 1000.0f;
                if (miss > worst) { worst = miss; detail = std::string (c.name) + " finger " + std::to_string (i + 1); }
            }
            ok = ok && finite (g.mesh());
        }
        check (worst < 4.0f, "fingertips land on their strings (mm)", std::to_string (worst) + " worst: " + detail);
        {
            // the barre index lies across every string from barreFrom up, just behind the fret
            g.fret (forChord (5, pcsOf ({ 5, 9, 0 }), 41), t, false);
            settle (g, t, t + 0.3);
            const auto& G = g.frame();
            const V3 tip = g.fingertip (0) - G.nut;
            const float across = perc3d::dot (tip, G.a), top = perc3d::dot (g.stringPoint (0.0f, 0.03f) - G.nut, G.a);
            check (across > top - 0.002f && across < top + 0.012f, "barre: the index tip just past the low E", std::to_string ((across - top) * 1000.0f) + " mm past");
        }
        // the pick crosses the strings on a down strum (low E side to high e side), and on an up strum back
        {
            const auto& G = g.frame();
            const float d = Guitarist::L - 0.16f;
            float minH = 1.0f, firstC = 0, lastC = 0;
            g.stroke (t, 0.8f, 0.0f, 5.0f, true);
            for (int k = 0; k < 6; ++k)
            {
                t += 0.01;
                g.update (t);
                const V3 p = g.pickTip() - g.stringPoint (2.5f, d);
                minH = std::min (minH, perc3d::dot (p, G.f));
                const float c = perc3d::dot (p, G.a);
                if (k == 0) firstC = c;
                lastC = c;
            }
            check (minH < 0.004f && firstC > 0.0f && lastC < 0.0f, "a down strum crosses the strings from the low E down",
                   "lowest " + std::to_string (minH * 1000.0f) + " mm, across " + std::to_string (firstC * 1000) + " -> " + std::to_string (lastC * 1000));
        }
        // feel: quiet strums only nod, loud ones bang; fast loud chugging spins the head; a big ringing chord: windmill
        auto playStrokes = [&] (Guitarist& p, double& tt, double every, float vel, double forS, bool chord, float& maxBang, float& maxSpin)
        {
            maxBang = maxSpin = 0.0f;
            double nextS = tt;
            const double end = tt + forS;
            for (; tt < end; tt += 1.0 / 60.0)
            {
                while (nextS <= tt) { p.stroke (nextS, vel, 0.0f, 5.0f, chord); nextS += every; }
                p.update (tt);
                maxBang = std::max (maxBang, p.headBang());
                maxSpin = std::max (maxSpin, p.headSpin());
                ok = ok && finite (p.mesh());
            }
        };
        float qb, qs, lb, ls, cb, cs;
        { Guitarist p; double tt = 0; playStrokes (p, tt, 0.5, 0.2f, 6.0, true, qb, qs); }
        { Guitarist p; double tt = 0; playStrokes (p, tt, 0.5, 0.95f, 6.0, true, lb, ls); }
        { Guitarist p; double tt = 0; playStrokes (p, tt, 0.11, 0.95f, 5.0, true, cb, cs); }
        std::printf ("  feel: quiet bang %.0f deg | loud bang %.0f deg spin %.2f | chugging spin %.2f\n", qb * 57.3f, lb * 57.3f, ls, cs);
        check (qb < 0.12f && lb > 0.25f && ls < 0.2f && cs > 0.7f, "nod when quiet, headbang when loud, spin when chugging");
        {
            Guitarist p;
            double tt = 0;
            float b, s;
            playStrokes (p, tt, 0.5, 0.82f, 3.0, true, b, s);
            const int before = p.windmills();
            p.stroke (tt, 1.0f, 0.0f, 5.0f, true);
            float highest = -1.0f;
            for (const double end = tt + 1.6; tt < end; tt += 1.0 / 60.0)
            {
                p.update (tt);
                highest = std::max (highest, p.pickingHand().y);
            }
            check (before == 0 && p.windmills() == 1 && highest > 1.7f, "a big ringing chord: one windmill, the hand over the head",
                   std::to_string (p.windmills()) + ", highest " + std::to_string (highest));
        }
        // a bend pushes the fretting finger (and its string) across the board; a palm mute moves the hand to the bridge
        {
            Guitarist p;
            double tt = 0;
            p.fret (forNote (69, 5, 3), tt, true);   // A on the G string, 14th fret? no: in 5th position
            p.stroke (tt, 0.7f, 3.0f, 3.0f, false);
            settle (p, tt, tt + 0.3);
            V3 target;
            int fing = -1;
            for (int i = 0; i < 4; ++i) if (p.fingerTarget (i, target)) fing = i;
            const V3 before = p.fingertip (fing);
            p.bend (2.0f, tt);
            settle (p, tt, tt + 0.2);
            const auto& G = p.frame();
            const float moved = perc3d::dot (p.fingertip (fing) - before, G.a) * 1000.0f;
            check (std::abs (moved) > 5.0f && p.bendString() >= 0, "a whole-step bend pushes the finger across (mm)", std::to_string (moved));
            p.bend (0.0f, tt);
            settle (p, tt, tt + 0.3);
            check (perc3d::len (p.fingertip (fing) - before) < 0.0015f, "letting the bend down brings it back");
            const V3 pickBefore = p.pickTip();
            p.palmMute (tt);
            settle (p, tt, tt + 0.3);
            const float towardBridge = perc3d::dot (pickBefore - p.pickTip(), G.n) * 1000.0f;
            check (p.muteAmount() > 0.8f && towardBridge > 50.0f, "palm mute: the hand back at the bridge (mm)", std::to_string (towardBridge));
        }
        // a solo raises the neck a little
        {
            Guitarist p;
            double tt = 0;
            for (int k = 0; k < 20; ++k) { p.fret (forNote (60 + (k % 5), 5, 2), tt, true); p.stroke (tt, 0.7f, 3.0f, 3.0f, false); settle (p, tt, tt + 0.15); }
            check (p.neckRaise() > 0.08f, "solo: the neck comes up", std::to_string (p.neckRaise()));
        }
        // cost: posing + the mesh + drawing a 900 x 600 view, per frame
        {
            Guitarist p;
            double tt = 0;
            perc3d::Camera cam;
            cam.yaw = 2.9f; cam.pitch = 0.2f; cam.dist = 4.0f;
            std::vector<std::uint32_t> px;
            std::vector<float> depth;
            p.update (tt);
            cam.target = (p.mesh().lo + p.mesh().hi) * 0.5f;
            cam.fit (p.mesh(), 900.0f, 600.0f);
            const auto t0 = std::chrono::steady_clock::now();
            int frames = 0;
            for (int k = 0; k < 120; ++k)
            {
                if (k % 7 == 0) p.stroke (tt, 0.9f, 0.0f, 5.0f, true);
                tt += 1.0 / 60.0;
                p.update (tt);
                perc3d::render (p.mesh(), cam, 900, 600, 1, px, &depth, nullptr, true);
                ++frames;
            }
            const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / frames;
            std::printf ("  %zu triangles, %.1f ms a frame\n", p.mesh().tris.size(), ms);
            check (ms < 30.0 && ok, "quick enough to draw at 30+ frames a second, all finite");
        }
    }
