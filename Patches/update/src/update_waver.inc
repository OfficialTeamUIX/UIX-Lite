/* Rock the cellwall XBG child frames around the parent Z axis. */
typedef struct ShellFrame {
    void* mesh;
    float matrix[16];
    struct ShellFrame* child;
    DWORD reserved;
    struct ShellFrame* sibling;
} ShellFrame;

typedef void (__attribute__((thiscall)) *DrawShellFrame)(ShellFrame*);
typedef void (STDCALL *ReadSystemTime)(unsigned long long*);

void __attribute__((thiscall)) patch_shell_waver(ShellFrame* root)
{
    DrawShellFrame draw = (DrawShellFrame)0x2bc7e;
    const BYTE* app = *(const BYTE**)0x97fd0;
    if (!root || !app || root != *(ShellFrame* const*)(app + 0x63c + 0x98)) {
        draw(root);
        return;
    }

    enum { MAX_SHELL_CHILDREN = 16 };
    ShellFrame* children[MAX_SHELL_CHILDREN];
    float original[MAX_SHELL_CHILDREN][16];
    unsigned count = 0;
    for (ShellFrame* node = root->child; node; node = node->sibling) {
        if (count == MAX_SHELL_CHILDREN) {
            draw(root);
            return;
        }
        children[count++] = node;
    }

    static DWORD previous;
    static float phase;
    unsigned long long time;
    ((ReadSystemTime)*(void**)0x12080)(&time);
    DWORD ticks = (DWORD)time;
    DWORD elapsed = ticks - previous;
    if (previous && elapsed <= 10000000u) {
        phase += (float)elapsed * 0.0000000039269908f;
        if (phase >= 6.2831853f) phase -= 6.2831853f;
    }
    previous = ticks;

    /* Match the dashboard's 0.75 RPM rate and default angular amplitude. */
    float angle, sine, cosine;
    __asm__ volatile("fsin" : "=t"(angle) : "0"(phase));
    angle *= 0.39269908f;
    __asm__ volatile("fsincos" : "=t"(cosine), "=u"(sine) : "0"(angle));
    for (unsigned i = 0; i < count; ++i) {
        float* matrix = children[i]->matrix;
        for (unsigned j = 0; j < 16; ++j) original[i][j] = matrix[j];
        /* Rotate the basis in parent space and keep the translation row intact. */
        for (unsigned j = 0; j < 3; ++j) {
            float x = original[i][4 * j];
            float y = original[i][4 * j + 1];
            matrix[4 * j] = cosine * x - sine * y;
            matrix[4 * j + 1] = cosine * y + sine * x;
        }
    }
    draw(root);
    for (unsigned i = 0; i < count; ++i)
        for (unsigned j = 0; j < 16; ++j) children[i]->matrix[j] = original[i][j];
}
