# Copie la télécommande Lyne Remote compilée (apps/remote/dist) à côté de
# Lyne Studio, qui la sert aux téléphones sur le réseau local.
# Appelé à chaque compilation :
#     cmake -D SRC=<apps/remote/dist> -D DST=<dossier de destination> -P copy-remote.cmake
# Sans PWA compilée, rien n'est copié : Lyne Studio l'indique dans son interface.

if(NOT DEFINED SRC OR NOT DEFINED DST)
    message(FATAL_ERROR "copy-remote.cmake : SRC et DST sont requis.")
endif()

if(EXISTS "${SRC}/index.html")
    file(REMOVE_RECURSE "${DST}")
    file(COPY "${SRC}/" DESTINATION "${DST}")
else()
    message(STATUS "Lyne Remote n'est pas compilée (${SRC}/index.html absent) : voir apps/remote/README.md")
endif()
