/* Disposable disk test. The host supplies the verified retail image and a
   copy of this diagnostic updater. The live dashboard is outside the test. */
static DWORD self_replace_test(void)
{
    static const char target[] = "\\Device\\Harddisk0\\Partition2\\xodash\\update.xbe";
#if defined(UIX_SELF_INTERRUPT) || defined(UIX_SELF_RECOVERY)
    static const char backup[] = "T:\\uixcut-backup.xbe";
    static const char intent[] = "T:\\uixcut-intent.ok";
    static const char commit[] = "T:\\uixcut-commit.ok";
#else
    static const char backup[] = "T:\\uixself-backup.xbe";
    static const char intent[] = "T:\\uixself-intent.ok";
    static const char commit[] = "T:\\uixself-commit.ok";
#endif
    static const char retail_hash[] = "7afc6a94ff065f321f50cb40ba7023766cad4f6de46af96fba85170192a79e36";
    static const DWORD retail_size = 2260992;

#ifdef UIX_SELF_RECOVERY
    static const char temporary[] = "\\Device\\Harddisk0\\Partition2\\xodash\\uixcut.old";
    static const char checkpoint[] = "T:\\uixcut-ready.ok";
    static const char restored[] = "T:\\uixcut-restored.ok";
    char original[65];
    DWORD used = 0;
    apply_step("read updater replacement intent", intent);
    HANDLE record = CreateFileA_(intent, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
    if (record == (HANDLE)-1) return 17;
    int ok = SetFilePointer_(record, 0, 0, 2) == 64 &&
             SetFilePointer_(record, 0, 0, 0) == 0 &&
             ReadFile_(record, original, 64, &used, 0) && used == 64;
    if (NtClose_(record) != 0 || !ok) return 17;
    original[64] = 0;
    for (DWORD i = 0; i < 64; ++i)
        if (hex_digit(original[i]) < 0) return 17;
    HANDLE completed = CreateFileA_(commit, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
    if (completed != (HANDLE)-1) { NtClose_(completed); return 17; }
    DWORD error = socket_error();
    if (error != 2 && error != 3) return 17;
    HANDLE saved = CreateFileA_(backup, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
    if (saved == (HANDLE)-1) return 17;
    DWORD size = SetFilePointer_(saved, 0, 0, 2);
    if (NtClose_(saved) != 0 || !size || size > 0x1000000u) return 17;
    Sha256 sha;
    sha256_init(&sha);
    sha256_update(&sha, (const BYTE*)retail_hash, 64);
    BYTE checkpoint_digest[32];
    sha256_final(&sha, checkpoint_digest);
    static const char hex[] = "0123456789abcdef";
    char expected[65];
    for (DWORD i = 0; i < 32; ++i) {
        expected[i*2] = hex[checkpoint_digest[i] >> 4];
        expected[i*2+1] = hex[checkpoint_digest[i] & 15];
    }
    expected[64] = 0;
    if (!digest_file(checkpoint, 0, 64, expected) || !digest_file(backup, 0, size, original))
        return 17;
    if (!digest_file(target, 1, size, original)) {
        if (native_exists(temporary) != 0 || !digest_file(target, 1, retail_size, retail_hash))
            return 17;
        if (!copy_and_swap(backup, temporary, target, size, original, 1)) return 20;
    }
    apply_step("record verified updater rollback", restored);
    return write_record(restored, original, 64) ? 27 : 20;
#else
    static const char temporary[] = "\\Device\\Harddisk0\\Partition2\\xodash\\uixself.new";
    static const char source[] = "T:\\uixself-retail.xbe";
    apply_step("verify self-replacement inputs", target);
    HANDLE live;
    if (open_live(&live, target, 0) < 0) return 17;
    DWORD size = SetFilePointer_(live, 0, 0, 2);
    Sha256 sha;
    BYTE digest[32];
    sha256_init(&sha);
    int ok = size && size <= 0x1000000u && SetFilePointer_(live, 0, 0, 0) == 0 &&
             hash_handle(live, size, &sha);
    if (NtClose_(live) != 0 || !ok) return 17;
    sha256_final(&sha, digest);
    static const char hex[] = "0123456789abcdef";
    char original[65];
    for (DWORD i = 0; i < sizeof(digest); ++i) {
        original[i*2] = hex[digest[i] >> 4];
        original[i*2+1] = hex[digest[i] & 15];
    }
    original[64] = 0;
    if (same_text(original, retail_hash) || native_exists(temporary) != 0 ||
        !digest_file(backup, 0, size, original) ||
        !digest_file(source, 0, retail_size, retail_hash)) return 17;

    apply_step("write self-replacement intent", intent);
    if (!write_record(intent, original, 64)) return 20;
    if (!copy_and_swap(source, temporary, target, retail_size, retail_hash, 1)) return 20;
#ifdef UIX_SELF_INTERRUPT
    static const char checkpoint[] = "T:\\uixcut-ready.ok";
    apply_step("record replacement before commit", checkpoint);
    return write_record(checkpoint, retail_hash, 64) ? 26 : 20;
#else
    apply_step("commit self-replacement", commit);
    return write_record(commit, retail_hash, 64) ? 25 : 20;
#endif
#endif
}
