//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  int N, lower, upper;
  assume(N > 0);
  assume(0 <= lower && lower <= upper && upper <= N);
  int array[N];
  //*-- computation
  int total = 0;
  // Skip the last element of a nonempty interval.
  for(int i = lower; i + 1 < upper; i++) {
    total = total + array[i];
  }
  //*-- specification
  assert_exp("(= total (sum array lower upper))");

  return 0;
}
