# engine_write_solution_filter(<file>)
#
# Writes a Visual Studio solution filter (.slnf) next to the generated solution that lists only our own projects:
# the solution folders Engine, Game, Tools, Tests and Benchmarks (see the folder block at the end of the top-level
# CMakeLists.txt). Open it instead of the .sln for day-to-day work. Visual Studio loads a listed project's
# dependencies by itself, so SDL, Lua and the other ThirdParty projects still build; they are just not listed.
# Only meaningful for the Visual Studio generators, where every target is a project. Call it after the FOLDER
# properties are set.
function(engine_write_solution_filter file)
    # Visual Studio 2026 (generator "Visual Studio 18") writes .slnx; older ones write .sln.
    if(CMAKE_GENERATOR MATCHES "Visual Studio (1[89]|[2-9][0-9])")
        set(solution_file "${PROJECT_NAME}.slnx")
    else()
        set(solution_file "${PROJECT_NAME}.sln")
    endif()
    set(wanted_folders Engine Game Tools Tests Benchmarks)
    set(entries "")

    function(engine_collect_projects dir out)
        get_property(subdirs DIRECTORY ${dir} PROPERTY SUBDIRECTORIES)
        set(found "")
        foreach(subdir IN LISTS subdirs)
            engine_collect_projects(${subdir} sub_found)
            list(APPEND found ${sub_found})
        endforeach()
        get_property(dir_targets DIRECTORY ${dir} PROPERTY BUILDSYSTEM_TARGETS)
        foreach(dir_target IN LISTS dir_targets)
            get_target_property(type ${dir_target} TYPE)
            if(NOT type STREQUAL "INTERFACE_LIBRARY")
                get_target_property(folder ${dir_target} FOLDER)
                if(folder IN_LIST wanted_folders)
                    get_target_property(binary_dir ${dir_target} BINARY_DIR)
                    file(RELATIVE_PATH relative_dir "${CMAKE_BINARY_DIR}" "${binary_dir}")
                    if(relative_dir STREQUAL "")
                        set(project "${dir_target}.vcxproj")
                    else()
                        set(project "${relative_dir}/${dir_target}.vcxproj")
                    endif()
                    list(APPEND found "${project}")
                endif()
            endif()
        endforeach()
        set(${out} "${found}" PARENT_SCOPE)
    endfunction()

    engine_collect_projects(${PROJECT_SOURCE_DIR} projects)
    list(SORT projects)
    set(json_projects "")
    foreach(project IN LISTS projects)
        string(REPLACE "/" "\\\\" project "${project}")
        string(APPEND json_projects "      \"${project}\",\n")
    endforeach()
    string(REGEX REPLACE ",\n$" "\n" json_projects "${json_projects}")
    file(WRITE "${file}"
"{
  \"solution\": {
    \"path\": \"${solution_file}\",
    \"projects\": [
${json_projects}    ]
  }
}
")
endfunction()
