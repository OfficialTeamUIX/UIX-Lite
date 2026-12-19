/* Route the retail dialog to one transaction at a time. */
enum { SETUP_INSTALL, SETUP_RESTORE, SETUP_RECOVER_UIX, SETUP_RECOVER_RETAIL, SETUP_BLOCKED,
       SETUP_MENU, SETUP_UNINITIALIZED, SETUP_CONFIRM_INSTALL, SETUP_CONFIRM_REPAIR,
       SETUP_CHECK_INSTALL };
static int setup_action = SETUP_UNINITIALIZED;
static int setup_restore_target;
enum { INSTALL_CHECK_PENDING, INSTALL_CHECK_CLEAR, INSTALL_CHECK_REPAIR, INSTALL_CHECK_UNAVAILABLE };
static int setup_check_result;
static int setup_repair_declined;
static int setup_repair_approved;
static DWORD setup_repair_result;
static BYTE setup_dpad_held, setup_dpad_pressed;
static BYTE setup_accept_held;
static const __CHAR16_TYPE__ setup_install_label[] = u"UIX_SETUP_ONE";
static const __CHAR16_TYPE__ setup_restore_label[] = u"UIX_SETUP_TWO";
static const __CHAR16_TYPE__ setup_exit_label[] = u"UIX_SETUP_EXIT";

void __attribute__((thiscall)) patch_setup_button_text(void* text_node, const WORD* label)
{
    typedef void (__attribute__((thiscall)) *SetText)(void*, const WORD*);
    if (label == (const WORD*)setup_restore_label) {
        *(float*)((BYTE*)text_node + 0x20) = 1.55f;
        *(float*)((BYTE*)text_node + 0x30) = 0.20f;
    }
    ((SetText)0x2d942)(text_node, label);
}

void __attribute__((thiscall)) patch_setup_button_sound(const BYTE* button, DWORD reject)
{
    /* The standalone menu reuses retail slots for its custom layout. */
    if (installer_standalone && setup_action == SETUP_MENU)
        reject = *(const DWORD*)(button + 0x40) == 0x5au;
    typedef void (__attribute__((thiscall)) *PlayButtonSound)(const BYTE*, DWORD);
    ((PlayButtonSound)0x2ccba)(button, reject);
}

static int setup_dialog_seen;
static int setup_menu_first_frame;

DWORD __attribute__((thiscall)) patch_setup_update(void* dialog, void* input, float delta)
{
    const BYTE* app = *(const BYTE**)0x97fd0;
    if (setup_menu_first_frame && app && dialog == app + 0x364) {
        /* Resource loading belongs to startup, not to the entrance animation. */
        setup_menu_first_frame = 0;
        delta = 0.0f;
        /* Play the native A-button select cue at the start of the entrance. */
        ((void (STDCALL *)(DWORD, DWORD))0x2cc8d)(1, 0);
    }
    typedef DWORD (__attribute__((thiscall)) *Update)(void*, void*, float);
    return ((Update)(*(void***)dialog)[3])(dialog, input, delta);
}

void patch_setup_draw(void)
{
    BYTE* app = *(BYTE**)0x97fd0;
    void* dialog = *(void**)0x97fe4;
    /* Retail draws its progress panel once before selecting the setup dialog. */
    if (dashboard_update && app) {
        if (dialog == app + 0x364)
            setup_dialog_seen = 1;
        else if (dialog == app + 0x4cc && !setup_dialog_seen)
            return;
    }

    typedef void (__attribute__((thiscall)) *Draw)(void*, DWORD);
    ((Draw)(*(void***)dialog)[2])(dialog, 0);
}

static int pending_transaction(const char* active, const char* commit, const char* restored)
{
    int started = native_exists(active), done = native_exists(commit), undone = native_exists(restored);
    if (started < 0 || done < 0 || undone < 0 || (done && undone) ||
        (!started && (done || undone))) return -1;
    return started && !done && !undone;
}

static int setup_pending(void)
{
    if (legacy_apply_pending() != 0) return SETUP_BLOCKED;
    int uix = pending_transaction(
        "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\uixbackup\\planactive.ok",
        "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\uixbackup\\plancommit.ok",
        "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\uixbackup\\planrestore.ok");
    int retail = pending_transaction(retail_active, retail_commit, retail_restored);
    if (uix < 0 || retail < 0 || (uix && retail)) return SETUP_BLOCKED;
    if (retail) return SETUP_RECOVER_RETAIL;
    return uix ? SETUP_RECOVER_UIX : SETUP_INSTALL;
}

static int setup_logs_prepared;

static DWORD STDCALL setup_check_installation(void* unused)
{
    (void)unused;
    if (!mount_staging_drive() || setup_pending() != SETUP_INSTALL || !remove_updater_logs()) {
        __atomic_store_n(&setup_check_result, INSTALL_CHECK_UNAVAILABLE, __ATOMIC_RELEASE);
        return 0;
    }
    setup_logs_prepared = 1;
#ifdef UIX_TRUSTED_INSTALLER
    installer_mode = dashboard_layout(&installer_alternate_dashboard);
    local_release = find_local_release();
    if (acquire_trusted_manifest() != 1) {
        __atomic_store_n(&setup_check_result, INSTALL_CHECK_UNAVAILABLE, __ATOMIC_RELEASE);
        return 0;
    }
#endif
    int result = verify_retained_retail_files() ? INSTALL_CHECK_REPAIR : INSTALL_CHECK_CLEAR;
    __atomic_store_n(&setup_check_result, result, __ATOMIC_RELEASE);
    return 0;
}

static DWORD run_combined_setup(void)
{
    int pending = setup_pending();
    if (pending == SETUP_BLOCKED || (installer_standalone && setup_action >= SETUP_MENU) ||
        (pending != SETUP_INSTALL && (!installer_standalone || pending != setup_action)) ||
        (pending == SETUP_INSTALL && (setup_action == SETUP_RECOVER_RETAIL || setup_action == SETUP_RECOVER_UIX)))
        return 34;
    if (pending == SETUP_INSTALL &&
        (!cleanup_committed_retail() || (!setup_logs_prepared && !remove_updater_logs()))) return 38;
    if (installer_standalone && setup_action == SETUP_RESTORE) {
        DWORD result = retail_transaction(0, 0, setup_restore_target);
        return result == 28 && (!cleanup_committed_retail() || !remove_updater_logs()) ? 38 : result;
    }
    if (installer_standalone && setup_action == SETUP_RECOVER_RETAIL) return retail_transaction(1, 0, 0);
    DWORD result = run_installer();
    if (setup_repair_approved && (result == 14 || result == 18 || result == 33)) {
        setup_repair_result = retail_transaction(0, retained_retail_candidates, 0);
        if (setup_repair_result != 28 && setup_repair_result != 14) {
            DWORD length = plan_text(0, "Retail repair did not commit. Result=");
            length = plan_number(length, setup_repair_result);
            length = plan_text(length, "\r\n");
            write_trace("T:\\uixrepair.log", plan_log, length);
        }
    }
    if ((result == 14 || result == 18 || result == 33) &&
        (!setup_repair_approved || setup_repair_result == 28) &&
        (!cleanup_committed_retail() || !remove_updater_logs())) return 38;
    return result;
}

int STDCALL patch_setup_input(const BYTE* input)
{
    int result = ((int (STDCALL *)(const BYTE*))0x26ae4)(input);
    if (installer_standalone && setup_action == SETUP_MENU) {
        BYTE direction = input[0] & 0x0c;
        setup_dpad_pressed = direction & ~setup_dpad_held;
        setup_dpad_held = direction;
        if (setup_dpad_pressed) return 1;
    }
    return result;
}

__attribute__((used, noinline))
static int STDCALL setup_accept_pressed(const BYTE* input)
{
    int pressed = *(const DWORD*)(input + 0x50) != 0 ||
                  (*(const WORD*)(input + 0x4c) & 0x10) != 0;
    if (!installer_standalone) return pressed;

    /* Keep the latch across dialogs, including the progress and result screens. */
    int accept = pressed && !setup_accept_held && setup_action != SETUP_CHECK_INSTALL;
    setup_accept_held = pressed || input[2] > 30 ||
                        (*(const WORD*)input & 0x10) != 0;
    return accept;
}

__attribute__((used, noinline))
static int setup_check_dialog_active(void)
{
    return installer_standalone && setup_action == SETUP_CHECK_INSTALL;
}

__attribute__((naked)) void patch_setup_accept(void)
{
    __asm__ volatile("pushl %edi\n\tcall setup_accept_pressed\n\t"
                     "pushal\n\tcall setup_check_dialog_active\n\t"
                     "testl %eax, %eax\n\tpopal\n\tjz 1f\n\t"
                     "movl $0x246a0, (%esp)\n\tretl\n"
                     "1:\ttestl %eax, %eax\n\tmovw 0x4c(%edi), %ax\n\t"
                     "jz 2f\n\tmovl $0x2462c, (%esp)\n"
                     "2:\tretl");
}

/* The retail progress dialog handles B before setup_dialog_reply sees it.
   Take its no-input path while preflight owns the progress panel. */
__attribute__((naked)) void patch_setup_check_buttons(void)
{
    __asm__ volatile("pushal\n\tcall setup_check_dialog_active\n\t"
                     "testl %eax, %eax\n\tpopal\n\tjz 1f\n\t"
                     "movl $0x2474d, (%esp)\n\tretl\n"
                     "1:\tcmpl %ebx, 0x50(%edi)\n\tje 2f\n\t"
                     "movl $0x2473d, (%esp)\n"
                     "2:\tretl");
}

void __attribute__((thiscall)) patch_setup_move(BYTE* dialog, DWORD left)
{
    typedef void (__attribute__((thiscall)) *Move)(void*, DWORD);
    if (!installer_standalone || setup_action != SETUP_MENU || !setup_dpad_held) {
        ((Move)0x2587b)(dialog, left);
        return;
    }
    if (setup_dpad_pressed != (left ? 0x04 : 0x08)) return;
    BYTE** buttons = *(BYTE***)(dialog + 0x124);
    BYTE** end = *(BYTE***)(dialog + 0x128);
    DWORD index = *(const DWORD*)(dialog + 0x158);
    if (!buttons || end <= buttons || index >= (DWORD)(end - buttons)) return;

    static const DWORD order[] = { 0x5b, 0x58, 0x5a };
    DWORD id = *(const DWORD*)(buttons[index] + 0x40);
    for (int i = 0; i < 3; ++i) {
        if (order[i] != id) continue;
        int next = i + (left ? -1 : 1);
        if (next >= 0 && next < 3) {
            typedef void (__attribute__((thiscall)) *FocusButton)(void*, DWORD, DWORD);
            ((FocusButton)0x25922)(dialog, order[next], 1);
        }
        break;
    }
}

static void setup_layout_menu(BYTE* dialog)
{
    static const struct {
        DWORD id;
        float x, y, z, width, shear_y, shear_z;
    } slots[] = {
        { 0x5b, 4.550f, -4.012f, -5.5836f, 0.750f, 0.045f, 0.019f },
        { 0x58, 5.632f, -4.355f, -5.5660f, 0.797f, 0.045f, 0.011f },
        { 0x5a, 6.669f, -4.741f, -5.5600f, 0.715f, 0.065f, 0.011f },
    };
    BYTE** buttons = *(BYTE***)(dialog + 0x124);
    BYTE** end = *(BYTE***)(dialog + 0x128);
    for (; buttons && buttons < end; ++buttons) {
        BYTE* button = *buttons;
        DWORD id = *(const DWORD*)(button + 0x40);
        BYTE* frame = *(BYTE**)(button + 4);
        if (!frame) continue;
        for (unsigned i = 0; i < sizeof(slots) / sizeof(slots[0]); ++i) {
            if (id != slots[i].id) continue;
            /* Match the projected widths and make each frame's X axis horizontal. */
            *(float*)(frame + 0x04) = slots[i].width;
            *(float*)(frame + 0x08) = slots[i].shear_y;
            *(float*)(frame + 0x0c) = slots[i].shear_z;
            *(float*)(frame + 0x34) = slots[i].x;
            *(float*)(frame + 0x38) = slots[i].y;
            *(float*)(frame + 0x3c) = slots[i].z;
            *(float*)(frame + 0x8c) = slots[i].width;
            break;
        }
    }
    typedef void (__attribute__((thiscall)) *FocusButton)(void*, DWORD, DWORD);
    ((FocusButton)0x25922)(dialog, 0x5b, 0);
}

__attribute__((thiscall, used, noinline))
static void setup_configure_dialog(void* dialog, BYTE* description)
{
    WORD formatted[256];
    const WORD* text = 0;
    BYTE translate = 0;
    if (installer_standalone) {
        if (setup_action == SETUP_UNINITIALIZED) {
            setup_action = setup_pending();
            if (setup_action == SETUP_INSTALL) {
                setup_action = SETUP_MENU;
                setup_menu_first_frame = 1;
            }
        }
        switch (setup_action) {
        case SETUP_CONFIRM_INSTALL:
            text = (const WORD*)u"UIX_SETUP_INSTALL";
            translate = 1;
            break;
        case SETUP_CONFIRM_REPAIR:
            text = (const WORD*)u"UIX_REPAIR_ASK";
            translate = 1;
            break;
        case SETUP_RESTORE:
            if (setup_restore_target == RESTORE_UNRECOGNIZED)
                text = (const WORD*)u"C:\\xboxdash.xbe is unrecognized.\n\nOverwrite it with the original Xbox Dashboard (5960)?";
            else {
                text = (const WORD*)u"UIX_SETUP_RESTORE";
                translate = 1;
            }
            break;
        case SETUP_RECOVER_UIX:
            text = (const WORD*)u"UIX_RECOVER_INSTALL";
            translate = 1;
            break;
        case SETUP_RECOVER_RETAIL:
            if (retail_recovery_is_repair()) {
                text = (const WORD*)u"UIX_REPAIR_RECOVER";
                translate = 1;
            } else {
                text = (const WORD*)u"UIX_RECOVER_RESTORE";
                translate = 1;
            }
            break;
        case SETUP_BLOCKED:
            text = (const WORD*)u"UIX_RECOVER_BLOCKED";
            translate = 1;
            break;
        case SETUP_MENU:
            text = (const WORD*)u"UIX_SETUP_MENU";
            translate = 1;
            *(const WORD**)(description + 0x10) = (const WORD*)setup_exit_label;    /* Right */
            *(const WORD**)(description + 0x14) = (const WORD*)setup_install_label; /* Left */
            *(const WORD**)(description + 0x18) = (const WORD*)setup_restore_label; /* Center */
            description[0x1c] = 1; /* Three button slots. */
            description[0x1d] = 1;
            break;
        default:
            text = (const WORD*)u"Install or update UIX Lite?";
            break;
        }
    } else if (dashboard_update) {
        text = (const WORD*)u"UIX_UPDATE_CONFIRM";
        translate = 1;
    }
    if (text) {
        if (translate) {
            typedef const WORD* (__attribute__((thiscall)) *Translate)(void*, const WORD*);
            void* translations = ((void* (*)(void))0x27cc0)();
            const WORD* localized = ((Translate)0x27517)(translations, text);
            unsigned i = 0;
            /* These entries use | so native Xlate parsing preserves tight line breaks. */
            for (; localized && localized[i] && i + 1 < sizeof(formatted) / sizeof(formatted[0]); ++i)
                formatted[i] = localized[i] == '|' ? '\r' : localized[i];
            formatted[i] = 0;
            text = formatted;
        }
        *(const WORD**)(description + 4) = text;
        description[8] = 0;
    }
    typedef void (__attribute__((thiscall)) *Configure)(void*, BYTE*);
    ((Configure)(*(void***)dialog)[0x40 / 4])(dialog, description);
    if (installer_standalone && setup_action == SETUP_CONFIRM_REPAIR) {
        typedef void (__attribute__((thiscall)) *FocusButton)(void*, DWORD, DWORD);
        ((FocusButton)0x25922)(dialog, 0x59, 0);
    }
    if (installer_standalone && setup_action == SETUP_MENU) {
        setup_dpad_held = setup_dpad_pressed = 0;
        setup_layout_menu(dialog);
    }
}

__attribute__((naked)) void patch_setup_dialog(void)
{
    __asm__ volatile("pushl 4(%esp)\n\tcall setup_configure_dialog\n\t"
                     "movl -4(%ebp), %eax\n\tretl $4");
}

static const WORD* setup_translate(const WORD* key)
{
    typedef const WORD* (__attribute__((thiscall)) *Translate)(void*, const WORD*);
    void* translations = ((void* (*)(void))0x27cc0)();
    return ((Translate)0x27517)(translations, key);
}

static void setup_progress_text(void* dialog, const WORD* key)
{
    typedef void (__attribute__((thiscall)) *SetText)(void*, const WORD*, DWORD);
    ((SetText)0x24491)(dialog, setup_translate(key), 0);
    /* The retail helper takes a hide flag, as used by completion dialogs. */
    ((void (__attribute__((thiscall)) *)(void*, DWORD))0x243c6)(dialog, 0);
}

__attribute__((used, noinline))
static DWORD setup_dialog_reply(void* app)
{
    volatile DWORD* const selection = (volatile DWORD*)0x97fe8;
    DWORD result = *selection;
    if (installer_standalone && setup_action == SETUP_CHECK_INSTALL) {
        *selection = 0;
        int check = __atomic_load_n(&setup_check_result, __ATOMIC_ACQUIRE);
        if (check == INSTALL_CHECK_PENDING) return 0;
        void* progress = (BYTE*)app + 0x4cc;
        setup_progress_text(progress, (const WORD*)0x13abc);
        if (check == INSTALL_CHECK_REPAIR)
            *(void**)0x97fe4 = (BYTE*)app + 0x364;
        if (check == INSTALL_CHECK_REPAIR) {
            setup_action = SETUP_CONFIRM_REPAIR;
            ((DWORD (__attribute__((thiscall)) *)(void*))0x17655)(app);
            return 0;
        }
        setup_action = SETUP_INSTALL;
        return 0x82000001u;
    }
    if (installer_standalone && setup_action == SETUP_CONFIRM_REPAIR && result) {
        setup_repair_approved = result == 0x82000001u;
        setup_repair_declined = !setup_repair_approved;
        setup_action = SETUP_INSTALL;
        return 0x82000001u;
    }
    if (installer_standalone &&
        (setup_action == SETUP_CONFIRM_INSTALL || setup_action == SETUP_RESTORE)) {
        if (result == 0x82000002u || result == 0x82000004u) {
            setup_action = SETUP_MENU;
            *selection = 0;
            ((DWORD (__attribute__((thiscall)) *)(void*))0x17655)(app);
            return 0;
        }
        if (result == 0x82000001u && setup_action == SETUP_CONFIRM_INSTALL) {
            if (setup_pending() == SETUP_INSTALL) {
                __atomic_store_n(&setup_check_done, 0, __ATOMIC_RELAXED);
                __atomic_store_n(&setup_check_total, 0, __ATOMIC_RELAXED);
                setup_action = SETUP_CHECK_INSTALL;
                *selection = 0;
                void* progress = (BYTE*)app + 0x4cc;
                setup_progress_text(progress, (const WORD*)u"UIX_CHECK_INSTALL");
                *(void**)0x97fe4 = progress;
                HANDLE thread = CreateThread_(0, 0x10000, setup_check_installation, 0, 0, 0);
                if (thread) NtClose_(thread);
                else __atomic_store_n(&setup_check_result, INSTALL_CHECK_UNAVAILABLE, __ATOMIC_RELEASE);
                return 0;
            }
            setup_action = SETUP_INSTALL;
        }
    }
    if (installer_standalone && setup_action == SETUP_MENU && result) {
        // The retail handler reuses Yes and No results across the three slots.
        const BYTE* dialog = (const BYTE*)app + 0x364;
        const BYTE* const* buttons = *(const BYTE* const* const*)(dialog + 0x124);
        const BYTE* const* end = *(const BYTE* const* const*)(dialog + 0x128);
        DWORD index = *(const DWORD*)(dialog + 0x158);
        DWORD button = buttons && end >= buttons && index < (DWORD)(end - buttons) && buttons[index] ?
                           *(const DWORD*)(buttons[index] + 0x40) : 0;
        if ((result == 0x82000002u && button == 0x5bu) ||
            (result == 0x82000001u && button == 0x58u)) {
            if (button == 0x5bu) setup_action = SETUP_CONFIRM_INSTALL;
            else {
                setup_restore_target = dashboard_restore_target();
                setup_action = SETUP_RESTORE;
            }
            *selection = 0;
            ((DWORD (__attribute__((thiscall)) *)(void*))0x17655)(app);
            return 0;
        }
        return 0x82000004u;
    }
    if (installer_standalone && setup_action == SETUP_BLOCKED && result)
        return 0x82000002u;
    return result;
}

__attribute__((naked)) void patch_setup_reply(void)
{
    __asm__ volatile("pushl %esi\n\tcall setup_dialog_reply\n\taddl $4, %esp\n\tretl");
}
