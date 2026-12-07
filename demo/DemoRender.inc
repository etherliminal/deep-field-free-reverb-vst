// Deep Field demo video renderer: dev builds only (DEEPFIELD_DEV), included inside the DeepFieldUI class body.
//
// DEEPFIELD_DEMO=<dir> renders <dir>/frames.tsv and <dir>/captions.tsv (written by demo/demo_video.cpp) offscreen at
// 1920x1080: the real plugin UI under a moving camera, plus captions and a mouse pointer. Frames are piped to ffmpeg
// as <dir>/video.mp4 and the process exits. DEEPFIELD_DEMO_STILLS="f1,f2,..." writes just those frames as PNGs
// (every frame is still drawn, so animated state such as the freeze glow matches the real render).

    struct DemoFrame {
        float t;
        float p[kParamCount];
        float glow, camX, camY, zoom, dim, black, curX, curY, curA;
        bool curDown;
        float spotX, spotY, spot, spotR;
    };

    struct DemoCaption {
        float t0, t1;
        std::string style, align;
        int r, g, b;
        std::string title, sub;
    };

    std::string fDemoDir;
    float fDemoImageScale = 0.0f;
    static constexpr uint32_t kDemoParams = 12; // parameter columns in frames.tsv

    static bool demoLoad(const std::string& dir, std::vector<DemoFrame>& frames, std::vector<DemoCaption>& caps)
    {
        FILE* f = std::fopen((dir + "/frames.tsv").c_str(), "r");
        if (f == nullptr)
            return false;
        char line[4096];
        while (std::fgets(line, sizeof(line), f))
        {
            if (line[0] == '#')
                continue;
            float v[28];
            int n = 0;
            char* s = line;
            while (n < 28)
            {
                char* end = nullptr;
                v[n] = std::strtof(s, &end);
                if (end == s) break;
                ++n;
                s = end;
            }
            if (n != 28)
                continue;
            DemoFrame d;
            d.t = v[1];
            // frames.tsv carries the 12 v1.2 parameters; later ones (the v1.3 twinkle envelope) stay at their defaults
            for (uint32_t i = 0; i < kParamCount; ++i) d.p[i] = i < kDemoParams ? v[2 + i] : kParamDefaults[i];
            d.glow = v[14]; d.camX = v[15]; d.camY = v[16]; d.zoom = v[17]; d.dim = v[18]; d.black = v[19];
            d.curX = v[20]; d.curY = v[21]; d.curA = v[22]; d.curDown = v[23] > 0.5f;
            d.spotX = v[24]; d.spotY = v[25]; d.spot = v[26]; d.spotR = v[27];
            frames.push_back(d);
        }
        std::fclose(f);

        f = std::fopen((dir + "/captions.tsv").c_str(), "r");
        if (f == nullptr)
            return false;
        while (std::fgets(line, sizeof(line), f))
        {
            line[std::strcspn(line, "\r\n")] = '\0';
            std::vector<std::string> fld;
            for (char* s = line;;)
            {
                char* tab = std::strchr(s, '\t');
                fld.push_back(tab ? std::string(s, (size_t)(tab - s)) : std::string(s));
                if (!tab) break;
                s = tab + 1;
            }
            if (fld.size() < 9)
                continue;
            DemoCaption c;
            c.t0 = std::strtof(fld[0].c_str(), nullptr);
            c.t1 = std::strtof(fld[1].c_str(), nullptr);
            c.style = fld[2];
            c.align = fld[3];
            c.r = std::atoi(fld[4].c_str());
            c.g = std::atoi(fld[5].c_str());
            c.b = std::atoi(fld[6].c_str());
            c.title = fld[7];
            c.sub = fld[8];
            caps.push_back(c);
        }
        std::fclose(f);
        return !frames.empty();
    }

    // classic arrow pointer, tip at (x, y)
    void demoCursor(float x, float y, float a, float pressAge)
    {
        static const float pts[7][2] = { { 0.0f, 0.0f }, { 0.0f, 21.0f }, { 4.8f, 16.6f }, { 8.2f, 24.2f },
                                         { 11.4f, 22.8f }, { 8.1f, 15.4f }, { 14.6f, 15.4f } };
        const float s = 1.3f;
        if (pressAge >= 0.0f && pressAge < 0.5f)
        {
            const float k = pressAge / 0.5f;
            beginPath();
            circle(x, y, 7.0f + 30.0f * k);
            strokeWidth(2.0f);
            strokeColor(rgba(255, 255, 255, 0.55f * (1.0f - k) * a));
            stroke();
        }
        for (int pass = 0; pass < 2; ++pass)
        {
            const float ox = pass == 0 ? 1.8f : 0.0f, oy = pass == 0 ? 2.6f : 0.0f;
            beginPath();
            for (int i = 0; i < 7; ++i)
            {
                const float px = x + ox + pts[i][0] * s, py = y + oy + pts[i][1] * s;
                if (i == 0) moveTo(px, py);
                else lineTo(px, py);
            }
            closePath();
            if (pass == 0)
            {
                fillColor(rgba(0, 0, 0, 0.35f * a));
                fill();
            }
            else
            {
                fillColor(rgba(255, 255, 255, 0.97f * a));
                fill();
                strokeWidth(1.3f);
                strokeColor(rgba(10, 12, 26, 0.9f * a));
                stroke();
            }
        }
    }

    void demoCaption(const DemoCaption& c, float a, float W, float H)
    {
        DGL_NAMESPACE::Rectangle<float> bounds;
        if (c.style == "center")
        {
            beginPath();
            rect(0, 0, W, H);
            fillPaint(boxGradient(W * 0.5f - 430.0f, H * 0.5f - 105.0f, 860.0f, 190.0f, 95.0f, 150.0f,
                                  rgba(0, 0, 0, 0.55f * a), rgba(0, 0, 0, 0.0f)));
            fill();
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            fontFaceId(fFontThin);
            fontSize(74.0f);
            fillColor(rgba(240, 242, 255, 0.98f * a));
            spacedText(W * 0.5f, H * 0.5f - 22.0f, 24.0f, c.title.c_str());
            if (!c.sub.empty())
            {
                fontFaceId(fFontLight);
                fontSize(25.0f);
                fillColor(rgba(c.r, c.g, c.b, 0.95f * a));
                spacedText(W * 0.5f, H * 0.5f + 58.0f, 5.0f, c.sub.c_str());
            }
            return;
        }

        const bool right = c.align == "right";
        const float margin = 112.0f;
        const bool line = c.style == "line";
        const float yTitle = H - 118.0f, ySub = line ? H - 46.0f : H - 64.0f;
        const bool centre = c.align == "center";

        // measure, for the scrim and right alignment
        float wTitle = 0.0f, wSub = 0.0f;
        if (!line)
        {
            fontFaceId(fFontLight);
            fontSize(50.0f);
            textLetterSpacing(15.0f);
            wTitle = textBounds(0, 0, c.title.c_str(), nullptr, bounds) - 15.0f;
        }
        fontFaceId(fFontLight);
        fontSize(line ? 36.0f : 26.0f);
        textLetterSpacing(line ? 1.5f : 1.0f);
        wSub = textBounds(0, 0, c.sub.c_str(), nullptr, bounds);
        const float w = std::max(wTitle, wSub);
        const float x0 = centre ? (W - w) * 0.5f : (right ? W - margin - w : margin);
        const float top = line ? ySub - 40.0f : yTitle - 52.0f;

        beginPath();
        rect(0, 0, W, H);
        fillPaint(boxGradient(x0 - 30.0f, top, w + 60.0f, H - 26.0f - top, 40.0f, 90.0f,
                              rgba(0, 0, 0, 0.50f * a), rgba(0, 0, 0, 0.0f)));
        fill();

        textAlign((centre ? ALIGN_CENTER : (right ? ALIGN_RIGHT : ALIGN_LEFT)) | ALIGN_BASELINE);
        const float xa = centre ? W * 0.5f + 1.0f : (right ? W - margin : margin);
        if (!line)
        {
            // short accent stroke above the title
            beginPath();
            const float lx = right ? W - margin - 46.0f : margin;
            rect(lx, yTitle - 60.0f, 46.0f, 2.0f);
            fillColor(rgba(c.r, c.g, c.b, 0.9f * a));
            fill();

            fontFaceId(fFontLight);
            fontSize(50.0f);
            textLetterSpacing(15.0f);
            fillColor(rgba(240, 242, 255, 0.98f * a));
            text(right ? xa + 15.0f : xa, yTitle, c.title.c_str(), nullptr);
        }
        fontFaceId(fFontLight);
        fontSize(line ? 36.0f : 26.0f);
        textLetterSpacing(line ? 1.5f : 1.0f);
        const int mr = (c.r + 225) / 2, mg = (c.g + 228) / 2, mb = (c.b + 245) / 2; // accent, lifted toward white
        fillColor(rgba(mr, mg, mb, 0.96f * a));
        text(right ? xa + (line ? 1.5f : 1.0f) : xa, ySub, c.sub.c_str(), nullptr);
    }

    void demoFrame(const DemoFrame& f, const std::vector<DemoCaption>& caps, float W, float H, float dt, float pressAge)
    {
        for (uint32_t i = 0; i < kParamCount; ++i)
            fValues[i] = f.p[i];
        fGlow = f.glow;
        const bool curOn = f.curA > 0.3f;
        fHover = curOn ? hitTest(f.curX, f.curY) : -1;
        fDrag = (curOn && f.curDown && isKnobId(fHover)) ? (int)knobParam(fHover) : -1;

        // backdrop: the sky again, dimmed and turned around, behind the plugin window
        beginPath();
        rect(0, 0, W, H);
        fillColor(rgba(3, 4, 10, 1.0f));
        fill();
        if (fBg && fBg->isValid())
        {
            const float bw = W * 1.12f, bh = bw * (float)art::kH / (float)art::kW;
            beginPath();
            rect(0, 0, W, H);
            fillPaint(imagePattern((W + bw) * 0.5f, (H + bh) * 0.5f, bw, bh, kPiF, *fBg, 0.30f));
            fill();
        }

        save();
        translate(W * 0.5f, H * 0.5f);
        scale(f.zoom, f.zoom);
        translate(-f.camX, -f.camY);
        beginPath();
        rect(-90.0f, -90.0f, art::kW + 180.0f, art::kH + 180.0f);
        fillPaint(boxGradient(0.0f, 5.0f, art::kW, art::kH, 6.0f, 42.0f, rgba(0, 0, 0, 0.8f), rgba(0, 0, 0, 0.0f)));
        fill();
        scissor(0, 0, art::kW, art::kH);
        drawScene(f.t, dt);
        resetScissor();
        beginPath();
        rect(0, 0, art::kW, art::kH);
        strokeWidth(1.2f / f.zoom);
        strokeColor(rgba(200, 210, 255, 0.16f));
        stroke();
        restore();

        // spotlight on the control being shown
        if (f.spot > 0.002f)
        {
            const float sx = W * 0.5f + (f.spotX - f.camX) * f.zoom, sy = H * 0.5f + (f.spotY - f.camY) * f.zoom;
            const float r = f.spotR * f.zoom;
            beginPath();
            rect(0, 0, W, H);
            fillPaint(radialGradient(sx, sy, r * 0.75f, r * 2.1f, rgba(0, 0, 0, 0.0f), rgba(0, 0, 0, 0.6f * f.spot)));
            fill();
        }

        if (f.dim > 0.001f)
        {
            beginPath();
            rect(0, 0, W, H);
            fillColor(rgba(0, 0, 0, f.dim));
            fill();
        }

        for (const DemoCaption& c : caps)
        {
            const float fade = 0.8f;
            const float a = clampf(std::min((f.t - c.t0) / fade, (c.t1 - f.t) / fade), 0.0f, 1.0f);
            if (a > 0.002f)
                demoCaption(c, a * a * (3.0f - 2.0f * a), W, H);
        }

        if (f.curA > 0.002f)
            demoCursor(W * 0.5f + (f.curX - f.camX) * f.zoom, H * 0.5f + (f.curY - f.camY) * f.zoom, f.curA, pressAge);

        if (f.black > 0.001f)
        {
            beginPath();
            rect(0, 0, W, H);
            fillColor(rgba(0, 0, 0, f.black));
            fill();
        }
    }

    void runDemo()
    {
        NanoVG::endFrame(); // close the frame DPF opened for the window; every video frame gets its own
        std::fflush(nullptr);

        std::vector<DemoFrame> frames;
        std::vector<DemoCaption> caps;
        if (!demoLoad(fDemoDir, frames, caps))
        {
            std::fprintf(stderr, "demo: cannot read %s/frames.tsv + captions.tsv\n", fDemoDir.c_str());
            std::fflush(nullptr);
            _exit(1);
        }

        std::vector<int> stills;
        if (const char* e = std::getenv("DEEPFIELD_DEMO_STILLS"))
            for (const char* s = e; *s;)
            {
                char* end = nullptr;
                const long v = std::strtol(s, &end, 10);
                if (end == s) break;
                stills.push_back((int)v);
                s = *end == ',' ? end + 1 : end;
            }

        const int W = 1920, H = 1080, fps = 30;
        GLuint fbo = 0, color = 0, depthStencil = 0;
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glGenRenderbuffers(1, &color);
        glBindRenderbuffer(GL_RENDERBUFFER, color);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, W, H);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
        glGenRenderbuffers(1, &depthStencil);
        glBindRenderbuffer(GL_RENDERBUFFER, depthStencil);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, W, H);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthStencil);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            std::fprintf(stderr, "demo: framebuffer incomplete\n");
            std::fflush(nullptr);
            _exit(1);
        }
        glViewport(0, 0, W, H);

        // background sharp at the closest zoom (3.4 output px per UI unit), mipmapped for the wide shots
        const auto t0 = std::chrono::steady_clock::now();
        fDemoImageScale = 3.6f;
        NanoVG::beginFrame(art::kW, art::kH, 1.0f); // ensureImages measures the lettering in a frame
        ensureImages();
        NanoVG::endFrame();
        std::fprintf(stderr, "demo: background %dx%d in %.1f s, %zu frames\n", artCache().background.w,
                     artCache().background.h,
                     std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), frames.size());

        FILE* pipe = nullptr;
        if (stills.empty())
        {
            const std::string cmd = "ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgba -s 1920x1080 -r 30 -i - "
                                    "-vf vflip -c:v libx264 -preset slow -crf 16 -tune film -pix_fmt yuv420p '"
                                    + fDemoDir + "/video.mp4'";
            pipe = popen(cmd.c_str(), "w");
            if (pipe == nullptr)
            {
                std::fprintf(stderr, "demo: cannot start ffmpeg\n");
                std::fflush(nullptr);
                _exit(1);
            }
        }

        std::vector<unsigned char> px((size_t)W * H * 4);
        float pressT = -100.0f;
        bool prevDown = false;
        int lastStill = -1;
        for (int s : stills) lastStill = std::max(lastStill, s);
        const auto r0 = std::chrono::steady_clock::now();
        for (size_t i = 0; i < frames.size(); ++i)
        {
            if (!stills.empty() && (int)i > lastStill)
                break;
            const DemoFrame& f = frames[i];
            if (f.curDown && !prevDown) pressT = f.t;
            prevDown = f.curDown;

            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            NanoVG::beginFrame(W, H, 1.0f);
            demoFrame(f, caps, (float)W, (float)H, 1.0f / fps, f.t - pressT);
            NanoVG::endFrame();

            const bool wantStill = std::find(stills.begin(), stills.end(), (int)i) != stills.end();
            if (pipe == nullptr && !wantStill)
                continue;
            glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            if (pipe != nullptr)
            {
                std::fwrite(px.data(), 1, px.size(), pipe);
            }
            else
            {
                char cmd[1024];
                std::snprintf(cmd, sizeof(cmd), "ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgba -s 1920x1080 -i - "
                              "-vf vflip -frames:v 1 '%s/still_%05d.png'", fDemoDir.c_str(), (int)i);
                if (FILE* sp = popen(cmd, "w"))
                {
                    std::fwrite(px.data(), 1, px.size(), sp);
                    pclose(sp);
                }
            }
            if (pipe != nullptr && i % 300 == 0)
            {
                const double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - r0).count();
                std::fprintf(stderr, "demo: frame %zu / %zu (%.1f fps)\n", i, frames.size(), (double)(i + 1) / el);
            }
        }
        int rc = 0;
        if (pipe != nullptr)
            rc = pclose(pipe);
        std::fprintf(stderr, "demo: done in %.0f s (ffmpeg %d)\n",
                     std::chrono::duration<double>(std::chrono::steady_clock::now() - r0).count(), rc);
        std::fflush(nullptr);
        _exit(rc == 0 ? 0 : 2);
    }

    // ------------------------------------------------------------------------------------------------ store images
    // DEEPFIELD_ASSETS=<dir> renders the store cover (1280x720) and thumbnail (600x600) from the real UI drawing code,
    // at twice the size, and has ffmpeg scale them down to <dir>/cover.png and <dir>/thumbnail.png. Then it exits.

    std::string fAssetDir;
    bool fDemoNoLabels = false; // drawKnob() skips its label and hint
    bool fDemoNoTitle = false; // drawTitle() draws nothing
    FontId fFontHead = -1;     // Montserrat SemiBold, loaded from a file for the YouTube titles

    // big text with a soft shadow under it; the caller sets the alignment
    void headText(float x, float y, float size, float spacing, const char* str, Color col, float s)
    {
        fontFaceId(fFontHead);
        fontSize(size);
        textLetterSpacing(spacing);
        fontBlur(10.0f * s);
        fillColor(rgba(0, 0, 0, 0.75f));
        text(x, y + 4.0f * s, str, nullptr);
        fontBlur(0.0f);
        fillColor(col);
        text(x, y, str, nullptr);
    }

    // the font size at which `str`, with letter spacing `em` times the size, is `width` wide
    float fitSize(FontId font, const char* str, float em, float width)
    {
        fontFaceId(font);
        fontSize(100.0f);
        textLetterSpacing(100.0f * em);
        DGL_NAMESPACE::Rectangle<float> b;
        const float w = textBounds(0, 0, str, nullptr, b) - 100.0f * em; // minus the spacing after the last letter
        return w > 0.0f ? 100.0f * width / w : 100.0f;
    }

    // YouTube A: the plugin itself, zoomed until it fills the frame, with its title redrawn big and bold
    void assetYouTubeA(float W, float H, float t)
    {
        const float s = W / 1280.0f;
        const float z = W / (float)art::kW; // the window exactly fills the width...
        const float top = art::kH - H / z;  // ...and its bottom edge meets the frame's
        save();
        scale(z, z);
        translate(0.0f, -top);
        scissor(0, 0, art::kW, art::kH);
        fDemoNoTitle = true;
        drawScene(t, 0.0f);
        fDemoNoTitle = false;
        resetScissor();
        restore();

        beginPath();
        rect(0, 0, W, 170.0f * s);
        fillPaint(linearGradient(0, 0, 0, 170.0f * s, rgba(0, 0, 0, 0.55f), rgba(0, 0, 0, 0.0f)));
        fill();
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        const float sp = 20.0f * s;
        headText(W * 0.5f + sp * 0.5f, 62.0f * s, 86.0f * s, sp, "DEEP FIELD", rgba(244, 246, 255, 1.0f), s);
    }

    // YouTube B: one huge Depth knob at two minutes, and the claim beside it
    void assetYouTubeB(float W, float H)
    {
        const float s = W / 1280.0f;
        beginPath();
        rect(0, 0, W, H);
        fillColor(rgba(3, 4, 10, 1.0f));
        fill();
        if (fBg && fBg->isValid())
        {
            const float bw = W * 1.04f, bh = bw * (float)art::kH / (float)art::kW;
            beginPath();
            rect(0, 0, W, H);
            fillPaint(imagePattern((W + bw) * 0.5f, (H + bh) * 0.5f, bw, bh, kPiF, *fBg, 0.85f));
            fill();
        }

        const KnobDef& k = kBig[0];
        const float cx = 340.0f * s, cy = 362.0f * s, z = 3.25f * s;
        beginPath();
        rect(0, 0, W, H);
        fillPaint(radialGradient(cx, cy, 150.0f * s, 900.0f * s, rgba(0, 0, 0, 0.0f), rgba(0, 0, 0, 0.7f)));
        fill();
        beginPath();
        rect(0, 0, W, H);
        fillPaint(radialGradient(cx, cy, 80.0f * s, 380.0f * s, accent(k, 0.26f), accent(k, 0.0f)));
        fill();
        save();
        translate(cx, cy);
        scale(z, z);
        translate(-k.cx, -k.cy);
        fDemoNoLabels = true;
        drawKnob(k, true);
        fDemoNoLabels = false;
        restore();

        // the claim, left-aligned in the right half, both lines the same width
        const float x0 = 660.0f * s, width = 548.0f * s, em1 = 0.03f, em2 = 0.16f, cap = 0.70f;
        const float size1 = fitSize(fFontHead, "2-MINUTE", em1, width);
        const float size2 = fitSize(fFontHead, "REVERB TAILS", em2, width);
        const float b1 = 322.0f * s, b2 = b1 + 26.0f * s + cap * size2; // baselines
        textAlign(ALIGN_LEFT | ALIGN_BASELINE);
        headText(x0, b1, size1, em1 * size1, "2-MINUTE", rgba(244, 246, 255, 1.0f), s);
        headText(x0, b2, size2, em2 * size2, "REVERB TAILS", rgba(184, 190, 255, 1.0f), s);
        beginPath();
        rect(x0, b2 + 42.0f * s, 52.0f * s, 3.0f * s);
        fillColor(accent(k, 0.95f));
        fill();
        fontFaceId(fFontLight);
        fontSize(28.0f * s);
        textLetterSpacing(9.0f * s);
        fillColor(rgba(214, 218, 246, 0.95f));
        text(x0, b2 + 92.0f * s, "DEEP FIELD", nullptr);
    }


    // the window, centred over the sky, with one line of type underneath
    void assetCover(float W, float H, float t)
    {
        const float s = W / 1280.0f;
        beginPath();
        rect(0, 0, W, H);
        fillColor(rgba(3, 4, 10, 1.0f));
        fill();
        if (fBg && fBg->isValid())
        {
            const float bw = W * 1.12f, bh = bw * (float)art::kH / (float)art::kW;
            beginPath();
            rect(0, 0, W, H);
            fillPaint(imagePattern((W + bw) * 0.5f, (H + bh) * 0.5f, bw, bh, kPiF, *fBg, 0.40f));
            fill();
        }

        const float z = 0.92f * s;
        const float ww = art::kW * z, wh = art::kH * z;
        const float wx = (W - ww) * 0.5f, wy = 34.0f * s;
        beginPath();
        rect(0, 0, W, H);
        fillPaint(radialGradient(W * 0.5f, wy + wh * 0.42f, 120.0f * s, 760.0f * s, rgba(110, 96, 230, 0.22f),
                                 rgba(110, 96, 230, 0.0f)));
        fill();

        save();
        translate(wx, wy);
        scale(z, z);
        beginPath();
        rect(-90.0f, -90.0f, art::kW + 180.0f, art::kH + 180.0f);
        fillPaint(boxGradient(0.0f, 8.0f, art::kW, art::kH, 6.0f, 46.0f, rgba(0, 0, 0, 0.85f), rgba(0, 0, 0, 0.0f)));
        fill();
        scissor(0, 0, art::kW, art::kH);
        drawScene(t, 0.0f);
        resetScissor();
        beginPath();
        rect(0, 0, art::kW, art::kH);
        strokeWidth(1.2f / z);
        strokeColor(rgba(200, 210, 255, 0.18f));
        stroke();
        restore();

        // one line underneath, in the style of the plugin's own subtitle
        const char* line = "PLUGIN FOR WINDOWS · MAC · LINUX";
        const float y = (wy + wh + H) * 0.5f + 2.0f * s, spacing = 7.0f * s;
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fontFaceId(fFontLight);
        fontSize(16.0f * s);
        fillColor(rgba(204, 209, 242, 0.94f));
        spacedText(W * 0.5f, y, spacing, line);
        DGL_NAMESPACE::Rectangle<float> bounds;
        const float tw = textBounds(0, 0, line, nullptr, bounds) - spacing;
        for (int side = -1; side <= 1; side += 2)
        {
            const float x0 = W * 0.5f + side * (tw * 0.5f + 26.0f * s), x1 = x0 + side * 110.0f * s;
            beginPath();
            moveTo(x0, y);
            lineTo(x1, y);
            strokeWidth(1.0f * s);
            strokePaint(linearGradient(x0, y, x1, y, rgba(160, 166, 220, 0.5f), rgba(160, 166, 220, 0.0f)));
            stroke();
        }
    }

    // one big Depth knob (labels off) on the sky, with the wordmark underneath
    void assetThumb(float W, float H)
    {
        const float s = W / 600.0f;
        beginPath();
        rect(0, 0, W, H);
        fillColor(rgba(3, 4, 10, 1.0f));
        fill();
        if (fBg && fBg->isValid())
        {
            const float bh = H * 1.08f, bw = bh * (float)art::kW / (float)art::kH;
            beginPath();
            rect(0, 0, W, H);
            fillPaint(imagePattern((W + bw) * 0.5f, (H + bh) * 0.5f, bw, bh, kPiF, *fBg, 0.75f));
            fill();
        }

        const KnobDef& k = kBig[0];
        const float cx = W * 0.5f, cy = 250.0f * s, z = 2.55f * s;
        beginPath();
        rect(0, 0, W, H);
        fillPaint(radialGradient(cx, cy, 120.0f * s, 470.0f * s, rgba(0, 0, 0, 0.0f), rgba(0, 0, 0, 0.62f)));
        fill();
        beginPath();
        rect(0, 0, W, H);
        fillPaint(radialGradient(cx, cy, 60.0f * s, 300.0f * s, accent(k, 0.24f), accent(k, 0.0f)));
        fill();

        save();
        translate(cx, cy);
        scale(z, z);
        translate(-k.cx, -k.cy);
        fDemoNoLabels = true;
        drawKnob(k, true);
        fDemoNoLabels = false;
        restore();

        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fontFaceId(fFontThin);
        fontSize(54.0f * s);
        fillColor(rgba(240, 242, 255, 0.98f));
        spacedText(W * 0.5f, 482.0f * s, 16.0f * s, "DEEP FIELD");
        fontFaceId(fFontLight);
        fontSize(17.5f * s);
        fillColor(rgba(196, 201, 240, 0.95f));
        spacedText(W * 0.5f, 534.0f * s, 7.0f * s, "DEEP SPACE REVERB");
    }

    void runAssets()
    {
        NanoVG::endFrame(); // close the frame DPF opened for the window
        std::fflush(nullptr);

        const int FW = 2560, FH = 1440;
        GLuint fbo = 0, color = 0, depthStencil = 0;
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glGenRenderbuffers(1, &color);
        glBindRenderbuffer(GL_RENDERBUFFER, color);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, FW, FH);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
        glGenRenderbuffers(1, &depthStencil);
        glBindRenderbuffer(GL_RENDERBUFFER, depthStencil);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, FW, FH);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthStencil);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            std::fprintf(stderr, "assets: framebuffer incomplete\n");
            std::fflush(nullptr);
            _exit(1);
        }
        fDemoImageScale = 3.6f;
        NanoVG::beginFrame(art::kW, art::kH, 1.0f); // ensureImages measures the lettering in a frame
        ensureImages();
        NanoVG::endFrame();

        // YouTube titles need a heavier weight than the UI's, to read at a few hundred pixels wide
        {
            const char* dir = std::getenv("DEEPFIELD_FONT_DIR");
            const std::string path = std::string(dir ? dir : "../../assets/fonts") + "/montserrat-latin-600-normal.ttf";
            fFontHead = createFontFromFile("mont600", path.c_str());
            if (fFontHead < 0)
            {
                std::fprintf(stderr, "assets: cannot load %s, using Medium\n", path.c_str());
                fFontHead = fFontMed;
            }
        }

        // a showcase setting with every section on
        float showcase[kParamCount];
        for (uint32_t i = 0; i < kParamCount; ++i)
            showcase[i] = kParamDefaults[i];
        showcase[kParamDepth] = 82.0f;     // 55 s
        showcase[kParamBloom] = 60.0f;
        showcase[kParamMovement] = 55.0f;
        showcase[kParamShimmer] = 40.0f;
        showcase[kParamShimmerMode] = 2.0f; // up + sub octave
        showcase[kParamTwinkle] = 35.0f;
        showcase[kParamTwReverb] = 75.0f;
        showcase[kParamTwDelay] = 57.0f;   // 376 ms
        showcase[kParamTwEchoes] = 45.0f;
        showcase[kParamTwCutoff] = 80.0f;  // 10.5 kHz
        showcase[kParamTwMode] = 1.0f;     // fifths
        showcase[kParamFreeze] = 0.0f;
        float t = 14.0f;
        if (const char* e = std::getenv("DEEPFIELD_ASSETS_T"))
            t = std::strtof(e, nullptr);

        // Draw the showcase once only to note where its lettering is, then build the sky again without the stars that
        // touch a letter. Below 100 % size a faint star one unit from the "r" of "star glints" made it read "stat".
        {
            std::vector<deepfield::art::Rect> boxes;
            for (uint32_t i = 0; i < kParamCount; ++i)
                fValues[i] = showcase[i];
            fGlow = 0.8f;
            fHover = fDrag = -1;
            glViewport(0, 0, art::kW, art::kH);
            NanoVG::beginFrame(art::kW, art::kH, 1.0f);
            fTextBoxes = &boxes;
            drawScene(t, 0.0f);
            fTextBoxes = nullptr;
            NanoVG::endFrame();
            ArtCache& cache = artCache();
            cache.background = art::renderBackground(cache.scale, &cache.twinkle, &boxes);
            fBg.reset();
            ensureImages();
            std::fprintf(stderr, "assets: kept stars off %zu pieces of text\n", boxes.size());
        }

        struct Job { const char* name; int w, h, outW, outH; };
        const Job jobs[] = { { "cover", 2560, 1440, 1280, 720 }, { "thumbnail", 1200, 1200, 600, 600 },
                             { "youtube_a", 2560, 1440, 1280, 720 }, { "youtube_b", 2560, 1440, 1280, 720 } };
        std::vector<unsigned char> px((size_t)FW * FH * 4);
        int failures = 0;
        for (const Job& j : jobs)
        {
            for (uint32_t i = 0; i < kParamCount; ++i)
                fValues[i] = showcase[i];
            fGlow = 0.8f;
            fFrozenGlow = 0.0f;
            fHover = fDrag = -1;

            glViewport(0, 0, j.w, j.h);
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            NanoVG::beginFrame(j.w, j.h, 1.0f);
            const std::string name = j.name;
            if (name == "cover")
                assetCover((float)j.w, (float)j.h, t);
            else if (name == "youtube_a")
                assetYouTubeA((float)j.w, (float)j.h, t);
            else
            {
                fValues[kParamDepth] = 100.0f; // the full two minutes
                if (name == "thumbnail")
                    assetThumb((float)j.w, (float)j.h);
                else
                    assetYouTubeB((float)j.w, (float)j.h);
            }
            NanoVG::endFrame();
            glReadPixels(0, 0, j.w, j.h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());

            char cmd[2048];
            std::snprintf(cmd, sizeof(cmd), "ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgba -s %dx%d -i - "
                          "-vf vflip,scale=%d:%d:flags=lanczos -pix_fmt rgb24 -frames:v 1 '%s/%s.png'",
                          j.w, j.h, j.outW, j.outH, fAssetDir.c_str(), j.name);
            FILE* p = popen(cmd, "w");
            if (p == nullptr) { ++failures; continue; }
            std::fwrite(px.data(), 1, (size_t)j.w * j.h * 4, p);
            if (pclose(p) != 0) ++failures;
            std::fprintf(stderr, "assets: %s/%s.png (%dx%d)\n", fAssetDir.c_str(), j.name, j.outW, j.outH);
        }
        std::fflush(nullptr);
        _exit(failures ? 2 : 0);
    }
