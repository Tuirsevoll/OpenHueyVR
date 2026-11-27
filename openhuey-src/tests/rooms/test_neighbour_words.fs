\ Neighbour objects and NPCs: the words the prompt's N6 adds, and that the seamless handover
\ and follower states are off in ordinary play. Headless:
\   build/openhuey-src/openhuey --test openhuey-src/tests/rooms/test_neighbour_words.fs
IN: test-neighbour-words
USING: tester engine room-names game ;

testing no seamless crossing and no follower in ordinary play
T{ seam-handover? -> 0 }T
T{ seam-follower? -> 0 }T

testing the room-role questions and the removed ghost
T{ -1 room-neighbour? -> 0 }T
T{ -1 room-live? -> 0 }T
T{ 1 neighbour-ghost -> }T

testing the neighbour toggles and their info
1 neighbour-objects
1 neighbour-npcs
1 neighbour-ai
0 neighbour-ghost
0 neighbour-tint
1 neighbour-log
neighbour-info
T{ seam-handover? -> 0 }T

test-summary
