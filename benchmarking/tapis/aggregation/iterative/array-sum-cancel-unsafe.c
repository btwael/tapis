//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  //*-- computation
  int sum = 0;
  unsigned int i = 0;
  while(i < N) {
    sum = sum + array[i];
    i++;
  }
  // The backward pass misses array[0].
  while(i > 1) {
    i--;
    sum = sum - array[i];
  }
  //*-- specification
  assert(sum == 0);

  return 0;
}
