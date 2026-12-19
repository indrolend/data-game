file(COPY "${source}/" DESTINATION "${destination}"
    FILES_MATCHING PATTERN "*.dbmesh" PATTERN "*.dbhuman" PATTERN "*.rgb" PATTERN "*.rgba")
