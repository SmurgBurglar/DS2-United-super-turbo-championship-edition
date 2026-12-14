// Dead Space 2 United by Richard Hafer.
void DrawSpecial(int w, int h) {
    AcquireSRWLockShared(&specials::viewLock);
    const specials::View v = specials::shared;
    ReleaseSRWLockShared(&specials::viewLock);
    if (!v.slot) return;
    const float s = h / 1080.0f, x = w - 150*s, y = 0.72f*h;
    const uint32_t tint = v.slot == 1 ? 0xffff7350u : 0xff60efffu;
    Band(x-117*s, y-67*s, x+117*s, y+84*s, 0xb0071219u);
    const auto& m = specials::models[v.slot];
    for (uint32_t i = 0; i < m.count; ++i) {
        const auto& t = m.tris[i];
        const float* p = t.xy;
        const float d = 150*s;
        Tri(x+d*p[0], y-d*p[1], x+d*p[2], y-d*p[3], x+d*p[4], y-d*p[5], t.color);
    }
    TextAt(x-104*s, y+54*s, specials::Name(v.slot), tint, s*0.54f);
    TextAt(x+60*s, y+54*s, "[K]", 0xffffffff, s*0.49f);
    Band(x-104*s, y+77*s, x-104*s+208*s*v.ready, y+80*s, tint);
    const float cx = w*0.5f, cy = h*0.5f;
    Diamond(cx,cy,3*s,tint);
    if (!v.count || GetTickCount()-v.flash > 210) return;
    coop_marks::Camera camera{};
    if (!CameraNow(camera,w,h)) return;
    float ax = cx, ay = cy;
    for (int i = 0; i < v.count; ++i) {
        const float world[] = {v.points[i].x,v.points[i].y,v.points[i].z};
        const auto at = coop_marks::Place(camera,world,float(w),float(h),0);
        if (!at.onScreen) break;
        const float dx = at.x-ax, dy = at.y-ay, len = std::sqrt(dx*dx+dy*dy);
        if (len > 1) {
            const float px = dy*s*2/len, py = -dx*s*2/len;
            Tri(ax+px,ay+py,ax-px,ay-py,at.x,at.y,tint);
            Tri(at.x+px,at.y+py,at.x-px,at.y-py,ax,ay,tint);
        }
        Diamond(at.x,at.y,7*s,tint);
        ax=at.x; ay=at.y;
    }
}
