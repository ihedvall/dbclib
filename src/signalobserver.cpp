/*
* Copyright 2022 Ingemar Hedvall
* SPDX-License-Identifier: MIT
 */

#include "dbc/signalobserver.h"
#include <algorithm>
#include <iomanip>
#include <limits>
#include <locale>

namespace dbc {

SignalObserver::SignalObserver(const Signal& signal)
: signal_(signal) {
  MaxSamples(signal.SampleCounter());
}

SignalObserver::~SignalObserver() = default;

std::shared_ptr<SignalObserver> SignalObserver::CreateSignalObserver(
    const Signal& signal) {
  auto observer = std::shared_ptr<SignalObserver>(new SignalObserver(signal));
  auto temp = std::shared_ptr<ISampleObserver>(observer);
  signal.AttachObserver(temp);
  return observer;
}

void SignalObserver::MaxSamples(size_t max_nof_samples) {
  if (max_nof_samples == 0) {
    value_list_.clear();
  } else {
    value_list_.resize(max_nof_samples);
  }
  ResetSampleIndex();
}

void SignalObserver::ResetSampleIndex() {
  sample_index_ = 0;
  nof_samples_ = 0;
}

size_t SignalObserver::FirstIndex() const {
  if (nof_samples_ < value_list_.size()) {
    return 0;
  }
  return sample_index_; // Next index == first index
}

size_t SignalObserver::LastIndex() const {
  if (nof_samples_ < value_list_.size()) {
    return sample_index_ > 0 ? sample_index_ - 1 : 0;
  }
  return sample_index_ > 0 ? sample_index_ - 1 : value_list_.size() - 1;
}

void SignalObserver::OnSample() {
  if (sample_index_ >= value_list_.size()) {
    return;
  }

  ChannelSample sample;
  sample.ns1970 = signal_.SampleTime();
  sample.can_id = signal_.SampleCanId();
  signal_.ChannelValue(sample.value);

  value_list_[sample_index_] = sample;
  ++sample_index_;
  if (sample_index_ >= value_list_.size()) {
    sample_index_ = 0;
  }
  if (nof_samples_ < value_list_.size()) {
    ++nof_samples_;
  } else {
    nof_samples_ = value_list_.size();
  }
}

size_t SignalObserver::SampleToIndex(size_t sample) const {
  size_t index = FirstIndex() + sample;
  if (index >= value_list_.size()) {
    index -= value_list_.size();
  }
  return index;
}

uint64_t SignalObserver::Time(size_t index) const {
    return index < value_list_.size() ? value_list_[index].ns1970 : 0;
}

uint32_t SignalObserver::CanId(size_t index) const {
  return index < value_list_.size() ? value_list_[index].can_id : 0;
}

std::pair<size_t, bool> SignalObserver::TimeToIndex(uint64_t time) const {
  size_t index;
  for (index = 0; index < value_list_.size(); ++index) {
      if (time == value_list_[index].ns1970) {
        break;
      }
  }
  return index < value_list_.size() ? std::pair<size_t, bool>{index, true}
      : std::pair<size_t, bool>(0, false);
}

size_t SignalObserver::NofValidSamples() const {
  return std::count_if(value_list_.cbegin(), value_list_.cend(),
                       [] (const ChannelSample& sample) {
    return sample.value.valid;
  });
}



template <>
bool SignalObserver::ChannelValue(size_t index, uint64_t& ns1970,
                                  std::string& value) const {
  if (index >= value_list_.size()) {
    return false;
  }
  const auto& sample = value_list_[index];
  bool valid = sample.value.valid;
  ns1970 = sample.ns1970;

  value.clear();

    switch (signal_.DataType()) {
      case SignalDataType::SignedData: {
        try {
          const int64_t temp = sample.value.signed_value;
          std::string enum_text;
          if (const bool exists = signal_.GetEnumString(temp, enum_text);
              exists) {
            value = std::move(enum_text);
          } else {
            value = std::move(std::to_string(temp));
          }
        } catch (const std::exception&) {
          valid = false;
        }
        break;
      }

      case SignalDataType::UnsignedData: {
        size_t bytes = signal_.BitLength() / 8;
        if ((signal_.BitLength() % 8) != 0) {
          ++bytes;
        }
        if (bytes > 8) {
          try {
            const auto& temp = sample.value.array_value;
            std::ostringstream out;
            for (const auto input : temp) {
              if (input == 0 || input == 0xFF) {
                break;
              }
              out << static_cast<char>(input);
            }
            value = out.str();
          } catch (const std::exception&) {
            valid = false;
          }
        } else {
          try {
            const uint64_t temp = sample.value.unsigned_value;
            std::string enum_text;
            if (const bool exists = signal_.GetEnumString(static_cast<int64_t>(temp), enum_text);
                exists) {
              value = std::move(enum_text);
            } else {
              value = std::move(std::to_string(temp));
            }
          } catch (const std::exception&) {
            valid = false;
          }
        }
        break;
      }

      case SignalDataType::FloatData: {
        try {
          const auto temp = static_cast<float>(sample.value.float_value);
          std::ostringstream conv;
          conv.imbue(std::locale::classic());
          conv << std::setprecision(std::numeric_limits<float>::max_digits10 + 1) << temp;
          value = std::move(conv.str());
        } catch (const std::exception&) {
          valid = false;
        }
        break;
      }

      case SignalDataType::DoubleData: {
        try {
          const double temp = sample.value.float_value;
          std::ostringstream conv;
          conv.imbue(std::locale::classic());
          conv << std::setprecision(std::numeric_limits<double>::max_digits10 + 1) << temp;
          value = std::move(conv.str());
        } catch (const std::exception&) {
          valid = false;
        }
        break;
      }
      default:
        valid = false;
        break;
    }
    if (!valid) {
      value = "*";
    }
    return valid;
}

template <>
bool SignalObserver::EngValue(size_t index, uint64_t& ns1970,
                              std::string& value) const {
  if (index >= value_list_.size()) {
    return false;
  }
  const auto& sample = value_list_[index];
  bool valid = sample.value.valid;
  ns1970 = sample.ns1970;

  value.clear();

  bool need_to_convert = true;
  // If it is an enumerate. We could convert the enum string but that's weird.
  if (!signal_.EnumList().empty()) {
    need_to_convert = false;
  }
  // Avoid truncation
  if (signal_.Scale() == 1.0 && signal_.Offset() == 0) {
    need_to_convert = false;
  }

  switch (signal_.DataType()) {
    case SignalDataType::SignedData: {
      int64_t channel = 0;
      valid = ChannelValue(index, ns1970, channel);
      std::string enum_text;
      if (const bool exists = signal_.GetEnumString(channel, enum_text);
          exists) {
        value = std::move(enum_text);
      } else if (need_to_convert) {
        auto temp = static_cast<double>(channel);
        temp *= signal_.Scale();
        temp += signal_.Offset();
        std::ostringstream conv;
        conv.imbue(std::locale::classic());
        conv << std::setprecision(std::numeric_limits<double>::max_digits10 + 1) << temp;
        value = std::move(conv.str());
      } else {
        value = std::move(std::to_string(channel));
      }
      break;
    }

    case SignalDataType::UnsignedData: {
      size_t bytes = signal_.BitLength() / 8;
      if ((signal_.BitLength() % 8) != 0) {
        ++bytes;
      }
      if (bytes > 8) {
        valid = ChannelValue(index, ns1970, value); // Return the channel value
      } else {
        uint64_t channel = 0;
        valid = ChannelValue(index, ns1970, channel);
        std::string enum_text;
        if (const bool exists = signal_.GetEnumString(static_cast<int64_t>(channel), enum_text);
            exists) {
          value = std::move(enum_text);
        } else if (need_to_convert) {
          auto temp = static_cast<double>(channel);
          temp *= signal_.Scale();
          temp += signal_.Offset();
          std::ostringstream conv;
          conv.imbue(std::locale::classic());
          conv << std::setprecision(std::numeric_limits<double>::max_digits10 + 1) << temp;
          value = std::move(conv.str());
        } else {
          value = std::move(std::to_string(channel));
        }
      }
      break;
    }

    case SignalDataType::FloatData: {
      float channel = 0;
      valid = ChannelValue(index, ns1970, channel);
      std::string enum_text;
      if (const bool exists = signal_.GetEnumString(static_cast<int64_t>(channel), enum_text);
          exists) {
        value = std::move(enum_text);
      } else if (need_to_convert) {
        auto temp = static_cast<double>(channel);
        temp *= signal_.Scale();
        temp += signal_.Offset();
        std::ostringstream conv;
        conv.imbue(std::locale::classic());
        conv << std::setprecision(std::numeric_limits<double>::max_digits10 + 1) << temp;
        value = std::move(conv.str());
      } else {
        value = std::move(std::to_string(channel));
      }
      break;
    }

    case SignalDataType::DoubleData: {
      double channel = 0;
      valid = ChannelValue(index, ns1970, channel);
      std::string enum_text;
      if (const bool exists = signal_.GetEnumString(static_cast<int64_t>(channel), enum_text);
          exists) {
        value = std::move(enum_text);
      } else if (need_to_convert) {
        auto temp = channel;
        temp *= signal_.Scale();
        temp += signal_.Offset();
        std::ostringstream conv;
        conv.imbue(std::locale::classic());
        conv << std::setprecision(std::numeric_limits<double>::max_digits10 + 1) << temp;
        value = std::move(conv.str());
      } else {
        value = std::move(std::to_string(channel));
      }
      break;
    }

    default:
      break;
  }
  if (!valid) {
    value = "*";
  }
  return valid;
}

}  // namespace dbc