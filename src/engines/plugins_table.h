/* Cabal - Legacy Game Implementations
 *
 * Engine plugins table for embedded build.
 * This replaces the auto-generated file from the configure system.
 */

#ifndef ENGINES_PLUGINS_TABLE_H
#define ENGINES_PLUGINS_TABLE_H

// Engine plugin declarations
#ifdef ENABLE_AGI
LINK_PLUGIN(AGI)
#endif

#ifdef ENABLE_GOB
LINK_PLUGIN(GOB)
#endif

#ifdef ENABLE_KYRA
LINK_PLUGIN(KYRA)
#endif

#ifdef ENABLE_SCI
LINK_PLUGIN(SCI)
#endif

#ifdef ENABLE_SCUMM
LINK_PLUGIN(SCUMM)
#endif

// the freeware games
#ifdef ENABLE_SKY
LINK_PLUGIN(SKY)
#endif
#ifdef ENABLE_QUEEN
LINK_PLUGIN(QUEEN)
#endif
#ifdef ENABLE_LURE
LINK_PLUGIN(LURE)
#endif
#ifdef ENABLE_DRASCULA
LINK_PLUGIN(DRASCULA)
#endif
#ifdef ENABLE_DREAMWEB
LINK_PLUGIN(DREAMWEB)
#endif
#ifdef ENABLE_PETKA
LINK_PLUGIN(PETKA)
#endif

#endif // ENGINES_PLUGINS_TABLE_H
