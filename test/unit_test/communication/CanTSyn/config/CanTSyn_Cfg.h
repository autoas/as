#ifndef CANTSYN_TEST_CFG_H
#define CANTSYN_TEST_CFG_H
#define CANTSYN_MAIN_FUNCTION_PERIOD 10
#define CANTSYN_CONVERT_MS_TO_MAIN_CYCLES(x)                                                       \
  (((x) + CANTSYN_MAIN_FUNCTION_PERIOD - 1) / CANTSYN_MAIN_FUNCTION_PERIOD)
#endif /* CANTSYN_TEST_CFG_H */
