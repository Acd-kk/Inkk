#pragma once

#include <QString>

namespace samples {
inline const QString conversions=QStringLiteral(R"md(| 已知 → 求 | 公式 | 常见题型 |
| --- | --- | --- |
| $P\rightarrow F$ | $F=P(1+i)^n$ | 一次存款，求未来本利和 |
| $F\rightarrow P$ | $P=F(1+i)^{-n}$ | 未来需要一笔钱，现在存多少 |
| $A\rightarrow F$ | $F=A\dfrac{(1+i)^n-1}{i}$ | 每期存钱，求最后积累金额 |
| $F\rightarrow A$ | $A=F\dfrac{i}{(1+i)^n-1}$ | 为达到未来目标，每期存多少 |
| $A\rightarrow P$ | $P=A\dfrac{1-(1+i)^{-n}}{i}$ | 已知还款能力，求最多贷款额 |
| $P\rightarrow A$ | $A=P\dfrac{i(1+i)^n}{(1+i)^n-1}$ | 已知贷款额，求等额还款额 |)md");

inline const QString rates=QStringLiteral(R"md(| 计息方式或问题 | 列式 | 结果 |
| --- | --- | --- |
| 半年计息一次，求有效年利率 | $(1+6\%)^2-1$ | $12.36\%$ |
| 季度计息一次，求有效年利率 | $(1+3\%)^4-1$ | 约 $12.5509\%$ |
| 每月计息一次，求有效年利率 | $(1+1\%)^{12}-1$ | 约 $12.6825\%$ |
| 每月计息一次，求一个季度的有效利率 | $(1+1\%)^3-1$ | $3.0301\%$ |)md");
} // namespace samples
