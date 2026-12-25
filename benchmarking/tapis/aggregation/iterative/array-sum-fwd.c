//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  int N;
  assume(N > 0);
  int array[N];
  //*-- computation
  int total = 0;
  for(int i = 0; i < N; i++) {
    total = total + array[i];
  }
  //*-- specification
  assert_exp("(= total (sum array 0 N))");

  return 0;
}
