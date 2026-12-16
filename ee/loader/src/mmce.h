// LUNA: physical MMCE cards are independent of file-based VMCs and game storage.
#ifndef LUNA_MMCE_H
#define LUNA_MMCE_H
void mmce_set_shared(const char *address, const char *bsd, int igr_enabled, int conflict);
unsigned int mmce_set_gameid(const char *gameid, const char *bsd, int enabled,
                             const char *launcher_path, int igr_enabled);
#endif
