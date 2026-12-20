# Streaming

`CompressionStream` / `DecompressionStream` 은 전체 데이터를 메모리에 올리지 않고 조각 단위로 처리한다.
지원 형식: Store · LZ4 Frame · Zstd · Raw DEFLATE · zlib · gzip (LZ4 Block 은 `UnsupportedOperation`). **Implemented**

## 상태

| 상태 | 의미 |
|---|---|
| Ready | 만들었거나 reset 직후 |
| Processing | 처리 중 (flush 완료 뒤 포함) |
| NeedInput | 입력을 모두 소비했다 |
| NeedOutput | 출력 버퍼가 찼다 — 비우고 (남은 입력과 함께) 다시 부른다 |
| Finished | 압축: 프레임을 닫았다 · 해제: 프레임 경계까지 모두 해제했다 |
| Error | 실패 — `reset()` 전까지 모든 호출이 `InvalidState` |

모든 호출은 `StreamStep{bytesConsumed, bytesProduced, status}` 로 정확한 입력 소비량과 출력 생성량을 돌려준다.

## 압축

```
create → [begin(pledgedSize)] → update* → [flush*] → finish* (Finished 까지) → [reset → ...]
```

- **update**: 가능한 만큼 소비. NeedOutput 이면 같은 남은 입력으로 다시.
- **flush**: 지금까지의 입력을 모두 출력으로 밀어낸다 → 받는 쪽이 지금까지의 데이터를 **모두 복원할 수 있다**. 프레임은 열려 있다.
  끝나면 Processing. (LZ4 Frame 은 블록을 닫고, Zstd 는 `ZSTD_e_flush`, DEFLATE 는 `Z_SYNC_FLUSH`.) flush 할 때마다 압축률이 조금 떨어진다.
- **finish**: 프레임을 닫는다 (끝 표시 · 체크섬 · 크기). Finished 가 될 때까지 다시 부른다. 그 뒤 update 는 `InvalidState`.
- **begin(pledgedSize)**: 원본 전체 크기를 미리 알리면 Zstd · LZ4 Frame 헤더에 기록된다. 실제 크기가 다르면
  넘치는 update 또는 finish 가 `InvalidArgument` (스트림은 Error).
- flush 가 끝나기 전 (NeedOutput) 에 update/finish 를 부르면 `InvalidState`.

## 해제

```
create → update* → finish()
```

- **update**: NeedOutput 이면 출력이 codec 안에 더 남아 있을 수 있다 — 입력을 다 소비했어도 다시 부른다.
  Finished 는 프레임 경계. 이어 붙은 프레임 (zstd · LZ4 Frame · gzip member) 은 계속 들어오면 이어서 해제된다.
- **finish**: "입력이 더 없다" 선언. 프레임 중간이면 **`TruncatedInput`** — 잘린 스트림을 정상 완료로 처리하지 않는다.
  빈 입력도 (Store 제외) 완전한 프레임이 없으므로 `TruncatedInput`. `expectedSize` · `expectedChecksum` 도 여기서 검증한다.
- 입력이 1 바이트씩 들어와도 된다: 프레임 경계 뒤의 바이트가 다음 프레임인지 판단하기에 모자라면 내부에 (최대 16 바이트) 모아 둔다.
- 뒤 데이터: `allowTrailingData = false` (기본) 면 마지막 프레임 뒤의 프레임 아닌 바이트는 `CorruptedData`.
  `true` 면 거기서 멈추고 `finish()` 결과의 `inputConsumed` 가 정확한 끝 위치다.
- `allowConcatenated = false` 면 첫 프레임 뒤는 뒤 데이터 규칙을 따른다.
- 진행 없는 호출 방지: NeedOutput 상태에서 빈 출력 버퍼로 부르면 `InvalidArgument`. 입력 · 출력이 다 있는데 codec 이 진행하지 못하면 `CorruptedData`.
- 출력 제한 (`maxOutputSize`) · 압축률 제한은 원본 크기를 모르는 스트림의 **누적 출력** 에 적용된다.

## Flush vs Finish

| | Flush | Finish |
|---|---|---|
| 지금까지의 데이터 복원 가능 | O | O |
| 프레임 닫힘 (끝 표시 · 체크섬) | X | O |
| 이후 update | 가능 | `InvalidState` (reset 필요) |
| 해제 쪽 `finish()` | `TruncatedInput` (프레임이 열려 있다) | 성공 |

예제: examples/streaming.cpp · 시험: tests/unit/test_stream.cpp (1 바이트 입력/출력, flush, reset, 잘림, 이어 붙이기, 뒤 데이터).
