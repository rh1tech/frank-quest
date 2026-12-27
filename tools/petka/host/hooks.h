/* FRANK Quest: what the petka engine tells tools/petka/host (PETKA_CHECK builds only).
 * SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PETKA_HOST_HOOKS_H
#define PETKA_HOST_HOOKS_H
void hostReaction(int obj, int opcode, unsigned index);			// a reaction of a script runs
void hostPhrase(int talker, const char *sound, bool found, const char *text);
void hostMissing(const char *kind, unsigned id, const char *name);	// a resource with a name and no file
void hostPicture(int differ, int l, int t, int r, int b);		// a frame against all of it drawn anew
#endif
