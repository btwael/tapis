//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int rec_array_sum(int array[], unsigned int i, unsigned int N) {
  if(i == N) {
    return 0;
  }
  return array[i] + rec_array_sum(array, i + 1, N);
}

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  //*-- computation
  int sum = rec_array_sum(array, 0, N);
  int backward = 0;
  unsigned int i = N;
  while(i > 0) {
    i--;
    backward = backward + array[i];
  }
  //*-- specification
  assert(sum == backward);

  return 0;
}
