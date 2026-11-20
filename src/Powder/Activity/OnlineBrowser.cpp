#include "OnlineBrowser.hpp"
#include "BrowserCommon.hpp"
#include "Preview.hpp"
#include "Votebars.hpp"
#include "Gui/Colors.hpp"
#include "Gui/Host.hpp"
#include "Gui/Icons.hpp"
#include "Gui/SdlAssert.hpp"
#include "Gui/StaticTexture.hpp"
#include "Gui/ViewUtil.hpp"
#include "client/http/SearchSavesRequest.h"
#include "client/http/ThumbnailRequest.h"
#include "client/http/SearchTagsRequest.h"
#include "client/Client.h"
#include "client/GameSave.h"
#include "common/platform/Platform.h"
#include "graphics/VideoBuffer.h"
#include "Common/Log.hpp"

namespace Powder::Activity
{
	namespace
	{
		constexpr Gui::View::Size dropdownTextPadding = 6;

		std::pair<ByteString, std::optional<ByteString>> ParseMotd(ByteString raw)
		{
			auto openAt = raw.find("{a:");
			if (openAt != raw.npos)
			{
				auto textAt = raw.find("|", openAt + 1);
				if (textAt != raw.npos)
				{
					auto closeAt = raw.find("}", textAt + 1);
					if (closeAt)
					{
						return {
							raw.substr(0, openAt) + raw.substr(textAt + 1, closeAt - textAt - 1) + raw.substr(closeAt + 1),
							raw.substr(openAt + 3, textAt - openAt - 3)
						};
					}
				}
			}
			return { raw, std::nullopt };
		}
	}

	OnlineBrowser::OnlineBrowser(Gui::Host &newHost, ThreadPool &newThreadPool) : Browser(newHost, newThreadPool)
	{
		// only exists so stuff doesn't have to be complete in OnlineBrowser.hpp
	}

	OnlineBrowser::~OnlineBrowser() = default;

	void OnlineBrowser::BeginSearch()
	{
		auto pageSize = GetPageSize();
		auto pageSizeLinear = pageSize.X * pageSize.Y;
		items = ItemsLoading{};
		searchSaves = std::make_unique<http::SearchSavesRequest>(query.page * pageSizeLinear, pageSizeLinear, query.str, period, sort, category);
		searchSaves->Start();
	}

	void OnlineBrowser::HandleTick()
	{
		if (searchTags && searchTags->CheckDone())
		{
			try
			{
				tags = TagsData{ searchTags->Finish() };
			}
			catch (const http::RequestError &ex)
			{
				tags = TagsError{ ex.what() };
			}
			searchTags.reset();
		}
		if (searchSaves && searchSaves->CheckDone())
		{
			try
			{
				auto [ itemCountOnAllPages, saves ] = searchSaves->Finish();
				ItemsData itemsData;
				itemsData.items = std::make_shared<decltype(itemsData.items)::element_type>();
				itemsData.itemCountOnAllPages = itemCountOnAllPages;
				itemsData.includesFeatured = searchSaves->GetIncludesFp();
				for (auto &save : saves)
				{
					auto item = std::make_shared<OnlineItem>();
					item->title = save->GetName().ToUtf8();
					item->onlineInfo = BrowserItem::OnlineInfo{
						save->GetUserName(),
						save->GetVotesUp(),
						save->GetVotesDown(),
						save->GetPublished(),
					};
					item->info = std::move(save);
					itemsData.items->push_back(std::move(item));
				}
				items = std::move(itemsData);
			}
			catch (const http::RequestError &ex)
			{
				items = ItemsError{ ex.what() };
			}
			searchSaves.reset();
		}
		if (auto *itemsData = std::get_if<ItemsData>(&items))
		{
			for (auto &item : *itemsData->items)
			{
				auto &onlineItem = static_cast<OnlineItem &>(*item);
				if (onlineItem.thumbnailRequest && onlineItem.thumbnailRequest->CheckDone())
				{
					try
					{
						auto original = onlineItem.thumbnailRequest->Finish();
						auto small = std::make_unique<VideoBuffer>(*original);
						small->Resize(GetSmallThumbnailSize(), true);
						onlineItem.thumbnail = ThumbnailData{
							std::make_unique<Gui::StaticTexture>(GetHost(), false, std::move(original)),
							std::make_unique<Gui::StaticTexture>(GetHost(), false, std::move(small)),
						};
					}
					catch (const http::RequestError &ex)
					{
						onlineItem.thumbnail = ThumbnailError{ ex.what() };
					}
					onlineItem.thumbnailRequest.reset();
				}
			}
		}
		if (auto *itemsData = std::get_if<ItemsData>(&items); itemsData && pageCountStale)
		{
			showingFeatured = itemsData->includesFeatured && !query.page;
		}
		Browser::HandleTick();
	}

	void OnlineBrowser::GuiSearchLeft()
	{
		auto user = Client::Ref().GetAuthUser();
		if (!user)
		{
			category = http::categoryNone;
		}
		BeginDropdown("category", category);
		SetEnabled(bool(user));
		SetSize(GetHost().GetCommonMetrics().bigButton);
		SetTextPadding(dropdownTextPadding, 0);
		DropdownItem(BuildString(Gui::iconPowder    , " ", "DEFAULT_LANG_ONLINEBROWSER_CATEGORY_PUBLIC"_St   ));
		DropdownItem(BuildString(Gui::iconFolderBody, " ", "DEFAULT_LANG_ONLINEBROWSER_CATEGORY_MYOWN"_St    ));
		DropdownItem(BuildString(Gui::iconFavorite  , " ", "DEFAULT_LANG_ONLINEBROWSER_CATEGORY_FAVORITES"_St));
		if (EndDropdown())
		{
			SetQuery({ 0, query.str });
			FocusQuery();
		}
	}

	void OnlineBrowser::GuiSearchRight()
	{
		BeginDropdown("period", period);
		SetSize(GetHost().GetCommonMetrics().bigButton);
		SetTextPadding(dropdownTextPadding, 0);
		DropdownItem("DEFAULT_LANG_ONLINEBROWSER_PERIOD_ALLTIME"_St  );
		DropdownItem("DEFAULT_LANG_ONLINEBROWSER_PERIOD_TODAY"_St    );
		DropdownItem("DEFAULT_LANG_ONLINEBROWSER_PERIOD_THISWEEK"_St );
		DropdownItem("DEFAULT_LANG_ONLINEBROWSER_PERIOD_THISMONTH"_St);
		DropdownItem("DEFAULT_LANG_ONLINEBROWSER_PERIOD_THISYEAR"_St );
		if (EndDropdown())
		{
			SetQuery({ 0, query.str });
			FocusQuery();
		}
		BeginDropdown("sort", sort);
		SetSize(GetHost().GetCommonMetrics().bigButton);
		SetTextPadding(dropdownTextPadding, 0);
		DropdownItem(BuildString(Gui::iconUnusedScoreOutline, " ", "DEFAULT_LANG_ONLINEBROWSER_SORT_BYVOTES"_St));
		DropdownItem(BuildString(Gui::iconDateOutline       , " ", "DEFAULT_LANG_ONLINEBROWSER_SORT_BYDATE"_St ));
		if (EndDropdown())
		{
			SetQuery({ 0, query.str });
			FocusQuery();
		}
	}

	void OnlineBrowser::GuiPaginationLeft()
	{
		if (showingFeatured)
		{
			BeginButton("tags", BuildString(Gui::iconTag, "\u0011\u0009", "DEFAULT_LANG_ONLINEBROWSER_TAGS"_St), showTagsWithFeatured ? ButtonFlags::stuck : ButtonFlags::none);
			SetSize(GetHost().GetCommonMetrics().bigButton);
			if (EndButton())
			{
				showTagsWithFeatured = !showTagsWithFeatured;
				FocusQuery();
			}
		}
		else
		{
			Browser::GuiPaginationLeft();
		}
	}

	void OnlineBrowser::GuiQuickNavTags()
	{
		auto tagsPanel = ScopedVPanel("tags");
		if (std::holds_alternative<TagsLoading>(tags))
		{
			if (!searchTags)
			{
				auto pageSize = GetTagPageSize();
				auto pageSizeLinear = pageSize.X * pageSize.Y;
				searchTags = std::make_unique<http::SearchTagsRequest>(0, pageSizeLinear, "");
				searchTags->Start();
			}
			Text("loading", "DEFAULT_LANG_ONLINEBROWSER_LOADINGTAGS"_St);
		}
		else if (auto *tagsData = std::get_if<TagsData>(&tags))
		{
			auto &items = tagsData->tags;
			auto pageSize = GetTagPageSize();
			SetSpacing(2);
			SetPadding(0, 3, 20);
			{
				auto populartags = ScopedHPanel("popularTags");
				SetParentFillRatio(0);
				ScopedComponent("before");
				BeginTextSeparator("separator", "DEFAULT_LANG_ONLINEBROWSER_POPULARTAGS"_St, 15, Gui::colorYellow.WithAlpha(255));
				SetParentFillRatio(4);
				EndTextSeparator();
				ScopedComponent("after");
			}
			for (auto y = 0; y < pageSize.Y; ++y)
			{
				auto yPanel = ScopedHPanel(y);
				SetSpacing(4);
				SetAlignment(Gui::Alignment::left);
				for (auto x = 0; x < pageSize.X; ++x)
				{
					auto xComponent = ScopedComponent(x);
					auto index = y * pageSize.X + x;
					if (index < int32_t(items.size()))
					{
						auto maxVotes = items[0].second;
						auto alpha = maxVotes ? (127 + (128 * items[index].second / maxVotes)) : 192;
						auto color = Rgba8(alpha, alpha, alpha, 255);
						if (IsHoveredVisually())
						{
							color.Red   = color.Red   * 5 / 6;
							color.Green = color.Green * 5 / 6;
						}
						SetCursor(Cursor::hand);
						SetHandleButtons(true);
						if (IsClicked(SDL_BUTTON_LEFT))
						{
							SetQuery({ 0, items[index].first });
							FocusQuery();
						}
						Text(index, items[index].first, color);
					}
				}
			}
		}
		else
		{
			auto &tagsError = std::get<TagsError>(tags);
			BeginText("error", tagsError.message, TextFlags::multiline);
			EndText();
		}
	}

	bool OnlineBrowser::GuiQuickNav()
	{
		if (!(showingFeatured && showTagsWithFeatured))
		{
			return false;
		}
		auto quickNav = ScopedHPanel("quickNav");
		auto cell = ScopedVPanel("cell"); // for sizing purposes
		SetSizeSecondary(GetSaveButtonSize().Y);
		{
			auto [ text, uri ] = ParseMotd(Client::Ref().GetMessageOfTheDay().ToUtf8());
			BeginText("motd", text, TextFlags::autoWidth);
			SetSize(15);
			SetTextPadding(6);
			SetParentFillRatioSecondary(0);
			if (uri)
			{
				SetCursor(Cursor::hand);
				SetHandleButtons(true);
				if (IsClicked(SDL_BUTTON_LEFT))
				{
					Platform::OpenURI(*uri);
				}
			}
			EndText();
		}
		GuiQuickNavTags();
		return true;
	}

	OnlineBrowser::Size2 OnlineBrowser::GetTagPageSize() const
	{
		return { 10, 4 };
	}

	void OnlineBrowser::PreviewItem(BrowserItem &item)
	{
		auto &onlineItem = static_cast<OnlineItem &>(item);
		std::optional<PlaneAdapter<std::vector<pixel>>> smallThumbnail;
		if (auto *thumbnailData = std::get_if<ThumbnailData>(&item.thumbnail))
		{
			smallThumbnail = thumbnailData->originalTexture->GetData();
		}
		OpenItemInternal(onlineItem, false, smallThumbnail);
	}

	void OnlineBrowser::OpenItemInternal(OnlineItem &onlineItem, bool quickOpen, std::optional<PlaneAdapter<std::vector<pixel>>> smallThumbnail)
	{
		auto preview = std::make_shared<Preview>(*game, onlineItem.info->id, onlineItem.info->Version, quickOpen, std::move(smallThumbnail));
		preview->SetGameStack(gameStack);
		preview->SetStacks(stacks);
		PushAboveThis(preview);
	}

	void OnlineBrowser::AcquireItemThumbnail(BrowserItem &item)
	{
		auto &onlineItem = static_cast<OnlineItem &>(item);
		if (!onlineItem.thumbnailRequest)
		{
			onlineItem.thumbnailRequest = std::make_unique<http::ThumbnailRequest>(onlineItem.info->GetID(), onlineItem.info->GetVersion(), GetOriginalThumbnailSize());
			onlineItem.thumbnailRequest->Start();
		}
	}

	void OnlineBrowser::OpenItem(BrowserItem &item)
	{
		auto &onlineItem = static_cast<OnlineItem &>(item);
		OpenItemInternal(onlineItem, true, std::nullopt);
	}

	void OnlineBrowser::GuiManage()
	{
		auto &itemsData = std::get<ItemsData>(items);
		auto bigButton = GetHost().GetCommonMetrics().bigButton;
		if (Button("delete", "DEFAULT_LANG_ONLINEBROWSER_DELETE"_St, bigButton))
		{
			for (auto &item : *itemsData.items)
			{
				if (item->selected)
				{
					Log("nyi"); // TODO-REDO_UI-TEXTBOX
				}
			}
		}
		if (Button("unpublish", "DEFAULT_LANG_ONLINEBROWSER_UNPUBLISH"_St, bigButton))
		{
			for (auto &item : *itemsData.items)
			{
				if (item->selected)
				{
					Log("nyi"); // TODO-REDO_UI-TEXTBOX
				}
			}
		}
		if (Button("favourite", "DEFAULT_LANG_ONLINEBROWSER_FAVOURITE"_St, bigButton))
		{
			for (auto &item : *itemsData.items)
			{
				if (item->selected)
				{
					Log("nyi"); // TODO-REDO_UI-TEXTBOX
				}
			}
		}
	}

	void OnlineBrowser::SetQueryMoreByThisUser(OnlineItem &onlineItem)
	{
		SetQuery({ 0, ByteString::Build("user:", onlineItem.info->GetUserName()) });
	}

	void OnlineBrowser::GuiSaveButtonContextmenu(BrowserItem &item)
	{
		auto &onlineItem = static_cast<OnlineItem &>(item);
		if (ContextmenuButton("preview", "DEFAULT_LANG_ONLINEBROWSER_CONTEXT_PREVIEW"_St))
		{
			PreviewItem(item);
		}
		if (ContextmenuButton("history", "DEFAULT_LANG_ONLINEBROWSER_CONTEXT_HISTORY"_St))
		{
			SetQuery({ 0, ByteString::Build("history:", onlineItem.info->GetID()) });
		}
		if (ContextmenuButton("moreByAuthor", "DEFAULT_LANG_ONLINEBROWSER_CONTEXT_MOREBYUSER"_St))
		{
			SetQueryMoreByThisUser(onlineItem);
		}
	}

	void OnlineBrowser::GuiSaveButtonHandleClicks(BrowserItem &item)
	{
		if (IsClicked(SDL_BUTTON_LEFT))
		{
			if (SDL_GetModState() & KMOD_CTRL)
			{
				OpenItem(item);
			}
			else
			{
				PreviewItem(item);
			}
		}
	}

	bool OnlineBrowser::HandleEvent(const SDL_Event &event)
	{
		auto handledByView = View::HandleEvent(event);
		switch (event.type)
		{
		case SDL_KEYDOWN:
			if (!event.key.repeat)
			{
				switch (event.key.keysym.sym)
				{
				case SDLK_F1:
					PushMessage("DEFAULT_LANG_ONLINEBROWSER_SEARCHHELP"_St(), "DEFAULT_LANG_ONLINEBROWSER_SEARCHHELPCONTENT"_St(), MessageDialogFlags::wide, nullptr);
					break;
				}
			}
			break;
		}
		if (MayBeHandledExclusively(event) && handledByView)
		{
			return true;
		}
		return false;
	}

	void OnlineBrowser::GuiTitle()
	{
		SetTitle("DEFAULT_LANG_ONLINEBROWSER_TITLE"_St());
	}

	void OnlineBrowser::GuiNoResults()
	{
		Text("empty", "DEFAULT_LANG_ONLINEBROWSER_NOSAVES"_St, Gui::colorGray.WithAlpha(255));
	}

	void OnlineBrowser::ClickItemSubtitle(BrowserItem &item)
	{
		auto &onlineItem = static_cast<OnlineItem &>(item);
		SetQueryMoreByThisUser(onlineItem);
	}
}
