//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  int N;
  assume(N > 0);
  int array[N];
  //*-- computation
  for(int i = 0; i < N; i++) {
    array[i] = 2;
  }
  int sum = 0;
  for(int i = 0; i < N; i++) {
    sum = sum + array[i];
  }
  //*-- specification
  assert(sum == 2 * N);

  return 0;
}
