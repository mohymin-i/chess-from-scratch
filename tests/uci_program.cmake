# Runs chess_uci the way a chess program does, over standard input and output, and checks its answers.
#   cmake -DPROGRAM=path/to/chess_uci -DINPUT=tests/uci_program.txt -P tests/uci_program.cmake
execute_process(COMMAND ${PROGRAM} INPUT_FILE ${INPUT} OUTPUT_VARIABLE output RESULT_VARIABLE result TIMEOUT 60)
if (NOT result EQUAL 0)
    message(FATAL_ERROR "chess_uci ended with ${result}:\n${output}")
endif()
foreach (line "id name Chess from Scratch [0-9.]+" "uciok" "readyok" "info depth 1 score mate 1 .* pv a1a8"
        "bestmove a1a8")
    if (NOT output MATCHES "\n${line}\r?\n")
        message(FATAL_ERROR "chess_uci didn't say \"${line}\":\n${output}")
    endif()
endforeach()
