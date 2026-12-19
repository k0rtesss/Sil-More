/* File: level-generation.h */
#ifndef INCLUDED_LEVEL_GENERATION_H
#define INCLUDED_LEVEL_GENERATION_H

#define LEVEL_SIZE_ROLL_1 17
#define LEVEL_SIZE_ROLL_2 14

/* Side length in tiles for a procedural floor and its two size rolls. */
int procedural_level_side(int depth, int roll1, int roll2);

#endif /* INCLUDED_LEVEL_GENERATION_H */
