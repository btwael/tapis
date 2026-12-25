//
// Copyright (c) 2022-2026 Wael-Amine Boutglay
//

int rec_array_count(int array[], unsigned int N, int value) {
  if(N == 0) {
    return 0;
  }
  int count = rec_array_count(array, N - 1, value);
  if(array[N - 1] == value) {
    return count + 1;
  }
  return count;
}

int main() {

  //*-- precondition
  unsigned int N;
  assume(N > 0);
  int array[N];
  int value;
  //*-- computation
  int count = rec_array_count(array, N, value);
  int forward = 0;
  for(unsigned int i = 0; i < N; i++) {
    if(array[i] == value) {
      forward++;
    }
  }
  //*-- specification
  assert(count == forward);

  return 0;
}
