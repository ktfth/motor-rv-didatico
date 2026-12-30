motor_rv_test(test_quant FONTES test_quant.cpp LIGA rv_quant ROTULOS quant)
add_test(NAME test_quant_cli COMMAND ${Python3_EXECUTABLE}
  ${CMAKE_CURRENT_SOURCE_DIR}/integration.py $<TARGET_FILE:motor-rv-quant> ${PROJECT_SOURCE_DIR})
set_tests_properties(test_quant_cli PROPERTIES LABELS quant)
