# Mesure de la recherche biblique sur le corpus de référence (tools/bible-bench.sh).
qt_add_executable(lyne-bible-bench bible_bench.cpp)
target_link_libraries(lyne-bible-bench PRIVATE lyne_studio_core)
