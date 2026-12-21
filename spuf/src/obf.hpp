#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace vesper::obf
{
	template <size_t N, uint32_t Seed>
	struct XorA
	{
		std::array<char, N> data{};

		constexpr XorA(const char(&s)[N])
		{
			for (size_t i = 0; i < N; ++i)
			{
				uint8_t k = static_cast<uint8_t>((Seed + i * 37u) ^ (Seed >> 8));
				data[i] = static_cast<char>(s[i] ^ k);
			}
		}

		std::string str() const
		{
			std::string out;
			if (N <= 1) return out;
			out.resize(N - 1);
			for (size_t i = 0; i < N - 1; ++i)
			{
				uint8_t k = static_cast<uint8_t>((Seed + i * 37u) ^ (Seed >> 8));
				out[i] = static_cast<char>(data[i] ^ k);
			}
			return out;
		}
	};

	template <size_t N, uint32_t Seed>
	struct XorW
	{
		std::array<wchar_t, N> data{};

		constexpr XorW(const wchar_t(&s)[N])
		{
			for (size_t i = 0; i < N; ++i)
			{
				uint16_t k = static_cast<uint16_t>((Seed + i * 53u) ^ (Seed >> 5));
				data[i] = static_cast<wchar_t>(s[i] ^ k);
			}
		}

		std::wstring str() const
		{
			std::wstring out;
			if (N <= 1) return out;
			out.resize(N - 1);
			for (size_t i = 0; i < N - 1; ++i)
			{
				uint16_t k = static_cast<uint16_t>((Seed + i * 53u) ^ (Seed >> 5));
				out[i] = static_cast<wchar_t>(data[i] ^ k);
			}
			return out;
		}
	};
}

#ifdef VSP_OBF
#undef VSP_OBF
#endif
#define VSP_OBF(s) ([]() { \
	constexpr ::vesper::obf::XorA<sizeof(s), static_cast<uint32_t>(__LINE__ * 2654435761u ^ __COUNTER__ * 40503u)> enc(s); \
	return enc.str(); \
}())

#ifdef VSP_OBFW
#undef VSP_OBFW
#endif
#define VSP_OBFW(s) ([]() { \
	constexpr ::vesper::obf::XorW<sizeof(s) / sizeof(wchar_t), static_cast<uint32_t>(__LINE__ * 2654435761u ^ __COUNTER__ * 40503u)> enc(s); \
	return enc.str(); \
}())
